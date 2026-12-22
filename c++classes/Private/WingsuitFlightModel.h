#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "WingsuitFlightModel.generated.h"

class FJsonObject;

/** Pilot inputs. */
USTRUCT(BlueprintType)
struct FWingsuitInputs
{
	GENERATED_BODY()

		/** -1 = roll left, +1 = roll right (commands roll rate) */
		UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wingsuit", meta = (ClampMin = "-1", ClampMax = "1"))
		float Roll = 0.f;

	/** -1 = push (dive, faster), +1 = pull (flare, slower) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wingsuit", meta = (ClampMin = "-1", ClampMax = "1"))
		float Pitch = 0.f;
};

/**
 * Wingsuit definition. Body axes: X = head direction, Y = right hand, Z = back.
 * Speeds are indicated (sea-level equivalent) airspeeds.
 */
USTRUCT(BlueprintType)
struct FWingsuitParams
{
	GENERATED_BODY()

	/** Texture (skin) of the aircraft, chosen in the task designer's TEXTURE dropdown. Empty = default texture. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Appearance") FString TextureName;

		// --- Performance (the polar is calibrated to hit these exactly) ---
		UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Performance") float BestGlideRatio = 3.f;
	/** Airspeed along the flight path at best glide */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Performance") float BestGlideSpeedKmh = 150.f;

	// --- Body & suit ---
	/** Jumper + suit + rig */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Body") float MassKg = 85.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Body") float WingAreaM2 = 1.6f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Body") float WingSpanM = 1.9f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Body") float ReferenceChordM = 0.9f;
	/** kg*m^2: X = roll (head axis), Y = pitch, Z = yaw */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Body") FVector Inertia = FVector(12.f, 23.f, 30.f);

	// --- Suit inflation: no lift / control until the suit is pressurized ---
	/** Airspeed where the suit starts to pressurize */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Inflation") float InflationStartSpeedKmh = 50.f;
	/** Airspeed where the suit is fully pressurized and controls are fully effective */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Inflation") float FullFlightSpeedKmh = 100.f;
	/** Time constant (s) for the suit to fill / deflate */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Inflation") float InflationTime = 0.8f;
	/** Lift of the uninflated body (flat-plate like) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Inflation") float BodyCL = 0.3f;
	/** Drag area (Cd*A) of the uninflated body, head-first */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Inflation") float DragAreaHeadDownM2 = 0.2f;
	/** Drag area (Cd*A) of the uninflated body, falling flat */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Inflation") float DragAreaFlatM2 = 0.5f;

	// --- Control ---
	/** Angle-of-attack change from neutral at full pitch input */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Control") float PitchRangeDeg = 11.f;
	/** Steady roll rate at full roll input, at best-glide speed */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Control") float MaxRollRateDegS = 90.f;

	// --- Stall ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Stall") float StallAlphaDeg = 22.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Stall") float StallSharpnessDeg = 2.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Stall") float PostStallCL = 0.8f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Stall") float PostStallCD = 1.f;

	// --- Stability (pilot sign convention) ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Stability") float PitchStability = -0.8f; // Cm per sin(alpha - trim)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Stability") float PitchDamping = -8.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Stability") float RollDamping = -0.4f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Stability") float DihedralEffect = -0.05f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Stability") float YawStability = 0.1f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Stability") float YawDamping = -0.15f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Stability") float SideForce = -0.3f;

	// --- Environment ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Environment") float WorldOriginAltitudeM = 0.f;
};

USTRUCT(BlueprintType)
struct FWingsuitState
{
	GENERATED_BODY()

		/** World location (cm) */
		UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wingsuit") FVector Location = FVector::ZeroVector;
	/** World velocity (cm/s) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wingsuit") FVector Velocity = FVector::ZeroVector;
	/** Body angular velocity (rad/s), UE quaternion convention */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wingsuit") FVector AngularVelocity = FVector::ZeroVector;
	UPROPERTY() FQuat Rotation = FQuat::Identity;
	/** 0 = deflated (falling), 1 = fully pressurized (flying) */
	UPROPERTY(BlueprintReadOnly, Category = "Wingsuit") float Inflation = 0.f;
	/** World origin (rebasing) that Location is relative to; maintained by StepWingsuit */
	UPROPERTY() FIntVector WorldOrigin = FIntVector::ZeroValue;
	UPROPERTY() bool bWorldOriginSet = false;
	/** Turbulence gusts (see FlightModelTurbulence.h): velocity (world, m/s) and air rotation (body, rad/s) */
	UPROPERTY() FVector GustVelocity = FVector::ZeroVector;
	UPROPERTY() FVector GustRates = FVector::ZeroVector;
};

USTRUCT(BlueprintType)
struct FWingsuitTelemetry
{
	GENERATED_BODY()

		UPROPERTY(BlueprintReadOnly, Category = "Wingsuit") float IndicatedAirspeedKmh = 0.f;
	UPROPERTY(BlueprintReadOnly, Category = "Wingsuit") float TrueAirspeedKmh = 0.f;
	/** Current gust speed (m/s) from Turbulence, e.g. for camera shake or wind sound */
	UPROPERTY(BlueprintReadOnly, Category = "Wingsuit") float GustMs = 0.f;
	UPROPERTY(BlueprintReadOnly, Category = "Wingsuit") float HorizontalSpeedKmh = 0.f;
	UPROPERTY(BlueprintReadOnly, Category = "Wingsuit") float VarioMs = 0.f;
	/** Ground glide ratio (0 when climbing) */
	UPROPERTY(BlueprintReadOnly, Category = "Wingsuit") float GlideRatio = 0.f;
	UPROPERTY(BlueprintReadOnly, Category = "Wingsuit") float AltitudeM = 0.f;
	UPROPERTY(BlueprintReadOnly, Category = "Wingsuit") float AngleOfAttackDeg = 0.f;
	UPROPERTY(BlueprintReadOnly, Category = "Wingsuit") float SideslipDeg = 0.f;
	UPROPERTY(BlueprintReadOnly, Category = "Wingsuit") float GLoad = 1.f;
	/** 0..1 - drive suit cloth / wind sound with this */
	UPROPERTY(BlueprintReadOnly, Category = "Wingsuit") float Inflation = 0.f;
	UPROPERTY(BlueprintReadOnly, Category = "Wingsuit") float StallAmount = 0.f;
	UPROPERTY(BlueprintReadOnly, Category = "Wingsuit") FRotator Rotation = FRotator::ZeroRotator;
};

UCLASS()
class COLAB_API UWingsuitFlightModel : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/**
	 * Advances the wingsuit simulation (sub-stepped at 120 Hz).
	 * @param DeltaTime       Real frame time (s).
	 * @param TimeMultiplier  1 = real time, 2/4/8 = accelerated, 0 = paused.
	 * @param WindVelocity    World wind in cm/s (not scaled by the multiplier).
	 * @param Turbulence      0..1 gust strength (e.g. rotor score from the WindTurbulence textures); 0 = calm.
	 */
	UFUNCTION(BlueprintCallable, Category = "Wingsuit", meta = (WorldContext = "WorldContextObject"))
		static void StepWingsuit(const UObject* WorldContextObject, const FWingsuitParams& Params, const FWingsuitInputs& Inputs,
			UPARAM(ref) FWingsuitState& State, float DeltaTime, float TimeMultiplier, FVector WindVelocity, float Turbulence,
			FWingsuitTelemetry& Telemetry);

	/**
	 * State at exit. InitialVelocity in cm/s world: aircraft velocity for a plane exit,
	 * ~zero (or a small run-up) for a BASE exit. The suit starts deflated.
	 */
	UFUNCTION(BlueprintPure, Category = "Wingsuit")
		static FWingsuitState MakeWingsuitState(FVector Location, FRotator Rotation, FVector InitialVelocity);

	UFUNCTION(BlueprintPure, Category = "Wingsuit")
		static FTransform GetWingsuitTransform(const FWingsuitState& State);

	/**
	 * Converts the JSON string sent by the task designer (WSparam / saveWSparam / main FLY) into params.
	 * Starts from BaseParams and overwrites only the fields present in the JSON (clamped to the slider ranges).
	 * OutName is the name typed in the menu (empty if none).
	 * Returns false if the string is not valid JSON (OutParams = BaseParams then).
	 */
	UFUNCTION(BlueprintCallable, Category = "Wingsuit")
		static bool WingsuitParamsFromJson(const FString& JsonString, const FWingsuitParams& BaseParams,
			FWingsuitParams& OutParams, FString& OutName);

	/** Same as WingsuitParamsFromJson, for C++ code that already has a parsed object. */
	static bool WingsuitParamsFromJsonObject(const TSharedPtr<FJsonObject>& Json, const FWingsuitParams& BaseParams,
		FWingsuitParams& OutParams, FString& OutName);
};