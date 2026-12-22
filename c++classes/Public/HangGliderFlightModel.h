#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "HangGliderFlightModel.generated.h"

class FJsonObject;

/** Pilot inputs (weight shift on the control bar). */
USTRUCT(BlueprintType)
struct FHangGliderInputs
{
	GENERATED_BODY()

		/** -1 = pull in (fast), 0 = hands off (trim), +1 = push out (slow / stall) */
		UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HangGlider", meta = (ClampMin = "-1", ClampMax = "1"))
		float Pitch = 0.f;

	/** -1 = shift left, +1 = shift right (commands roll rate) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HangGlider", meta = (ClampMin = "-1", ClampMax = "1"))
		float Roll = 0.f;

	/** Drogue (approach) chute out. Setting it false releases / collapses it. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HangGlider")
		bool bDeployDrogue = false;
};

/** Glider definition. Speeds are indicated (sea-level equivalent) airspeeds. Body: X keel fwd, Y right, Z up. */
USTRUCT(BlueprintType)
struct FHangGliderParams
{
	GENERATED_BODY()

	/** Texture (skin) of the aircraft, chosen in the task designer's TEXTURE dropdown. Empty = default texture. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Appearance") FString TextureName;

		// --- Performance (calibrated to hit these) ---
		/** Hands-off speed */
		UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Performance") float TrimSpeedKmh = 37.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Performance") float BestGlideRatio = 13.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Performance") float BestGlideSpeedKmh = 42.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Performance") float StallSpeedKmh = 27.f;
	/** Speed with the bar fully pulled in */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Performance") float MaxSpeedKmh = 85.f;

	// --- Mass & geometry ---
	/** Pilot + harness + gear */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Geometry") float PilotWeightKg = 80.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Geometry") float GliderMassKg = 30.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Geometry") float WingAreaM2 = 14.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Geometry") float WingSpanM = 10.f;
	/** kg*m^2: X = roll, Y = pitch, Z = yaw (about the hang point) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Geometry") FVector Inertia = FVector(300.f, 120.f, 350.f);

	// --- Airfoil / stall ---
	/** Billowed sail: negative zero-lift angle */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Airfoil") float ZeroLiftAlphaDeg = -6.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Airfoil") float StallSharpnessDeg = 1.5f;
	/** How far past the stall a full push-out commands */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Airfoil") float PushOutMarginDeg = 3.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Airfoil") float PostStallCL = 0.8f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Airfoil") float PostStallCD = 1.2f;

	// --- Weight-shift control ---
	/** Steady roll rate at full roll input, at trim speed */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Control") float MaxRollRateDegS = 30.f;
	/** Below this load factor the pilot starts to float and weight shift loses authority */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Control") float WeightShiftMinG = 0.5f;

	// --- Stability (pilot sign convention) ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Stability") float PitchStability = -1.f;
	/** High value = sail damping; keeps stall recoveries and speed oscillations short */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Stability") float PitchDamping = -40.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Stability") float RollDamping = -0.5f;
	/** Roll damping when stalled (positive = autorotation, wing drop) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Stability") float StalledRollDamping = 0.2f;
	/** Autorotation saturates: a fully stalled wing drops at most at about this roll rate (at stall speed) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Stability") float MaxWingDropRateDegS = 40.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Stability") float DihedralEffect = -0.08f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Stability") float RollFromYawRate = 0.1f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Stability") float YawStability = 0.05f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Stability") float YawDamping = -0.1f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Stability") float AdverseYaw = -0.03f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Stability") float SideForce = -0.3f;

	// --- Drogue chute ---
	/** Cd*A of the open drogue (~1 m diameter chute = ~1.0) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drogue") float DrogueDragAreaM2 = 1.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drogue") float DrogueOpenTime = 1.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drogue") float DrogueCollapseTime = 0.3f;
	/** Pilot's distance below the hang point: drogue pulls the pilot back -> nose up */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drogue") float PilotHangDepthM = 1.2f;

	// --- Environment ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Environment") float WorldOriginAltitudeM = 0.f;
};

USTRUCT(BlueprintType)
struct FHangGliderState
{
	GENERATED_BODY()

		/** World location of the hang point (cm) */
		UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HangGlider") FVector Location = FVector::ZeroVector;
	/** World velocity (cm/s) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HangGlider") FVector Velocity = FVector::ZeroVector;
	/** Body angular velocity (rad/s), UE quaternion convention */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HangGlider") FVector AngularVelocity = FVector::ZeroVector;
	UPROPERTY() FQuat Rotation = FQuat::Identity;
	/** 0 = packed / collapsed, 1 = fully open */
	UPROPERTY(BlueprintReadOnly, Category = "HangGlider") float DrogueOpen = 0.f;
	/** World origin (rebasing) that Location is relative to; maintained by StepHangGlider */
	UPROPERTY() FIntVector WorldOrigin = FIntVector::ZeroValue;
	UPROPERTY() bool bWorldOriginSet = false;
	/** Turbulence gusts (see FlightModelTurbulence.h): velocity (world, m/s) and air rotation (body, rad/s) */
	UPROPERTY() FVector GustVelocity = FVector::ZeroVector;
	UPROPERTY() FVector GustRates = FVector::ZeroVector;
};

USTRUCT(BlueprintType)
struct FHangGliderTelemetry
{
	GENERATED_BODY()

		UPROPERTY(BlueprintReadOnly, Category = "HangGlider") float IndicatedAirspeedKmh = 0.f;
	UPROPERTY(BlueprintReadOnly, Category = "HangGlider") float TrueAirspeedKmh = 0.f;
	/** Current gust speed (m/s) from Turbulence, e.g. for camera shake or wind sound */
	UPROPERTY(BlueprintReadOnly, Category = "HangGlider") float GustMs = 0.f;
	UPROPERTY(BlueprintReadOnly, Category = "HangGlider") float VarioMs = 0.f;
	/** Ground glide ratio (0 when climbing) */
	UPROPERTY(BlueprintReadOnly, Category = "HangGlider") float GlideRatio = 0.f;
	UPROPERTY(BlueprintReadOnly, Category = "HangGlider") float AltitudeM = 0.f;
	UPROPERTY(BlueprintReadOnly, Category = "HangGlider") float AngleOfAttackDeg = 0.f;
	UPROPERTY(BlueprintReadOnly, Category = "HangGlider") float SideslipDeg = 0.f;
	UPROPERTY(BlueprintReadOnly, Category = "HangGlider") float GLoad = 1.f;
	UPROPERTY(BlueprintReadOnly, Category = "HangGlider") float StallAmount = 0.f;
	/** 0..1: how much weight shift works right now (drops near zero-g) */
	UPROPERTY(BlueprintReadOnly, Category = "HangGlider") float WeightShiftAuthority = 1.f;
	UPROPERTY(BlueprintReadOnly, Category = "HangGlider") float DrogueOpen = 0.f;
	UPROPERTY(BlueprintReadOnly, Category = "HangGlider") float DrogueDragN = 0.f;
	UPROPERTY(BlueprintReadOnly, Category = "HangGlider") FRotator Rotation = FRotator::ZeroRotator;
};

UCLASS()
class COLAB_API UHangGliderFlightModel : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/**
	 * Advances the hang glider simulation (sub-stepped at 120 Hz).
	 * @param DeltaTime       Real frame time (s).
	 * @param TimeMultiplier  1 = real time, 2/4/8 = accelerated, 0 = paused.
	 * @param WindVelocity    World wind in cm/s (not scaled by the multiplier). Thermals / ridge lift go in Z.
	 * @param Turbulence      0..1 gust strength (e.g. rotor score from the WindTurbulence textures); 0 = calm.
	 */
	UFUNCTION(BlueprintCallable, Category = "HangGlider", meta = (WorldContext = "WorldContextObject"))
		static void StepHangGlider(const UObject* WorldContextObject, const FHangGliderParams& Params, const FHangGliderInputs& Inputs,
			UPARAM(ref) FHangGliderState& State, float DeltaTime, float TimeMultiplier, FVector WindVelocity, float Turbulence,
			FHangGliderTelemetry& Telemetry);

	/** Creates a state flying straight ahead at trim speed. */
	UFUNCTION(BlueprintPure, Category = "HangGlider")
		static FHangGliderState MakeHangGliderState(const FHangGliderParams& Params, FVector Location, FRotator Rotation);

	UFUNCTION(BlueprintPure, Category = "HangGlider")
		static FTransform GetHangGliderTransform(const FHangGliderState& State);

	/**
	 * Converts the JSON string sent by the task designer (HGparam / saveHGparam / main FLY) into params.
	 * Starts from BaseParams and overwrites only the fields present in the JSON (clamped to the slider ranges).
	 * OutName is the name typed in the menu (empty if none).
	 * Returns false if the string is not valid JSON (OutParams = BaseParams then).
	 */
	UFUNCTION(BlueprintCallable, Category = "HangGlider")
		static bool HangGliderParamsFromJson(const FString& JsonString, const FHangGliderParams& BaseParams,
			FHangGliderParams& OutParams, FString& OutName);

	/** Same as HangGliderParamsFromJson, for C++ code that already has a parsed object. */
	static bool HangGliderParamsFromJsonObject(const TSharedPtr<FJsonObject>& Json, const FHangGliderParams& BaseParams,
		FHangGliderParams& OutParams, FString& OutName);
};