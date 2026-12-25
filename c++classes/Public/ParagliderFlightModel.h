// Fill out your copyright notice in the Description page of Project Settings.



#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "ParagliderFlightModel.generated.h"

class FJsonObject;

UENUM(BlueprintType)
enum class EParagliderClass : uint8
{
	EN_A   UMETA(DisplayName = "EN-A"),
	EN_B   UMETA(DisplayName = "EN-B"),
	EN_C   UMETA(DisplayName = "EN-C"),
	EN_D   UMETA(DisplayName = "EN-D"),
	Custom UMETA(DisplayName = "Custom")
};

/** Pilot inputs. */
USTRUCT(BlueprintType)
struct FParagliderInputs
{
	GENERATED_BODY()

		/** 0 = hands up, 1 = full left brake */
		UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Paraglider", meta = (ClampMin = "0", ClampMax = "1"))
		float BrakeLeft = 0.f;

	/** 0 = hands up, 1 = full right brake */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Paraglider", meta = (ClampMin = "0", ClampMax = "1"))
		float BrakeRight = 0.f;

	/** 0 = trim, 1 = full speed bar */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Paraglider", meta = (ClampMin = "0", ClampMax = "1"))
		float SpeedBar = 0.f;
};

/** What makes a wing class. Speeds are at ReferenceWingLoading and scale with sqrt(loading). */
USTRUCT(BlueprintType)
struct FParagliderClassData
{
	GENERATED_BODY()

		UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Class") float TrimSpeedKmh = 37.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Class") float AcceleratedSpeedKmh = 51.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Class") float StallSpeedKmh = 21.f;
	/** All-up weight / flat area (kg/m^2) at which the speeds above apply */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Class") float ReferenceWingLoading = 3.4f;
	/** Used when Params.AspectRatio is 0 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Class") float TypicalAspectRatio = 5.5f;
	/** CD0 of canopy + lines */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Class") float ProfileDrag = 0.021f;
	/** Smaller = more abrupt stall */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Class") float StallSharpnessDeg = 0.8f;
	/** Angle of attack where the leading edge folds; lower = more collapse resistant */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Class") float CollapseAlphaDeg = -2.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Class") float PitchDamping = -10.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Class") float RollDamping = -0.2f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Class") float YawDamping = -0.1f;
	/** Forward surge of a stalled wing once the brakes are released (below ~0.6 it may stay stalled) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Class") float StallRecovery = 0.9f;
	/** How hard a wing that hangs far behind the pilot surges forward with the brakes released; higher classes more */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Class") float SurgeStrength = 0.7f;
	/** >1 = soft first part of brake travel; higher classes have shorter, sharper brakes */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Class") float BrakeCurve = 1.7f;
};

USTRUCT(BlueprintType)
struct FParagliderParams
{
	GENERATED_BODY()

	/** Texture (skin) of the aircraft, chosen in the task designer's TEXTURE dropdown. Empty = default texture. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Appearance") FString TextureName;

		UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wing") EParagliderClass WingClass = EParagliderClass::EN_B;
	/** Only used when WingClass is Custom. Start from GetParagliderClassPreset. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wing", meta = (EditCondition = "WingClass == EParagliderClass::Custom"))
		FParagliderClassData CustomClass;

	/** Pilot + harness + reserve + gear */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wing") float PilotWeightKg = 90.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wing") float WingMassKg = 5.f;
	/** Flat area */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wing") float WingAreaM2 = 28.f;
	/** Flat aspect ratio; 0 = typical for the class */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wing") float AspectRatio = 0.f;
	/** Pilot (carabiners) to the canopy centre */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wing") float LineLengthM = 7.2f;

	// --- Advanced (shared by all classes) ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Advanced") float ZeroLiftAlphaDeg = -2.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Advanced") float StallAlphaDeg = 20.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Advanced") float PostStallCL = 0.3f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Advanced") float PostStallCD = 0.75f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Advanced") float CollapseWidthDeg = 0.5f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Advanced") float OswaldEfficiency = 0.85f;
	/** Cd*A of pilot + harness */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Advanced") float PilotDragAreaM2 = 0.35f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Advanced") float BrakeCD = 0.12f;
	/** How far past max lift full brakes push the wing (guarantees the stall) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Advanced") float StallMarginDeg = 4.f;
	/** Time constant (s) for hands/feet; 0 = instant. Yanking the brakes can stall the wing! */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Advanced") float ControlResponseTime = 0.3f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Advanced") float YawStability = 0.04f;
	/** Fraction of yaw stability lost when the wing is stalled */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Advanced") float StallYawLoss = 0.9f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Advanced") float WorldOriginAltitudeM = 0.f;

	// --- Handling overrides (set from the in-game menu); 0 = use the wing class value ---
	/** >1 = soft first part of brake travel */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Advanced") float BrakeCurve = 0.f;
	/** CnR override (negative = damping) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Advanced") float YawDamping = 0.f;
	/** ClP override (negative = damping) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Advanced") float RollDamping = 0.f;
	/** CmQ override (negative = damping) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Advanced") float PitchDamping = 0.f;
};

/** Derived numbers for UI / debugging and for placing the canopy mesh. */
USTRUCT(BlueprintType)
struct FParagliderSpecs
{
	GENERATED_BODY()

		UPROPERTY(BlueprintReadOnly, Category = "Paraglider") float TakeoffWeightKg = 0.f;
	UPROPERTY(BlueprintReadOnly, Category = "Paraglider") float WingLoading = 0.f;
	UPROPERTY(BlueprintReadOnly, Category = "Paraglider") float AspectRatio = 0.f;
	UPROPERTY(BlueprintReadOnly, Category = "Paraglider") float FlatSpanM = 0.f;
	UPROPERTY(BlueprintReadOnly, Category = "Paraglider") float ProjectedSpanM = 0.f;
	UPROPERTY(BlueprintReadOnly, Category = "Paraglider") float MeanChordM = 0.f;
	UPROPERTY(BlueprintReadOnly, Category = "Paraglider") float TrimSpeedKmh = 0.f;
	UPROPERTY(BlueprintReadOnly, Category = "Paraglider") float AcceleratedSpeedKmh = 0.f;
	UPROPERTY(BlueprintReadOnly, Category = "Paraglider") float StallSpeedKmh = 0.f;
	/** Attach the canopy mesh here (relative to the actor / pilot) */
	UPROPERTY(BlueprintReadOnly, Category = "Paraglider") FVector CanopyOffsetCm = FVector::ZeroVector;
	UPROPERTY(BlueprintReadOnly, Category = "Paraglider") FVector Inertia = FVector::ZeroVector;
};

USTRUCT(BlueprintType)
struct FParagliderCalibration
{
	GENERATED_BODY()

		UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Paraglider") float TrimIncidenceRad = 0.f;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Paraglider") float AcceleratedIncidenceRad = 0.f;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Paraglider") float BrakeIncidenceRad = 0.f;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Paraglider") float BrakeCamberCL = 0.f;
	/** False if the solver didn't converge (speeds unreachable for this wing) */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Paraglider") bool bValid = false;
	/** Fingerprint of the wing this was computed for; a change triggers recalibration */
	UPROPERTY() int32 SourceHash = 0;
};

USTRUCT(BlueprintType)
struct FParagliderState
{
	GENERATED_BODY()

		/** World location of the pilot / CG (cm) */
		UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Paraglider") FVector Location = FVector::ZeroVector;
	/** World velocity (cm/s) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Paraglider") FVector Velocity = FVector::ZeroVector;
	/** Body angular velocity (rad/s), UE quaternion convention */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Paraglider") FVector AngularVelocity = FVector::ZeroVector;
	UPROPERTY() FQuat Rotation = FQuat::Identity;
	UPROPERTY(BlueprintReadOnly, Category = "Paraglider") FParagliderInputs SmoothedInputs;
	UPROPERTY(BlueprintReadOnly, Category = "Paraglider") FParagliderCalibration Calibration;
	/** World origin (rebasing) that Location is relative to; maintained by StepParaglider */
	UPROPERTY() FIntVector WorldOrigin = FIntVector::ZeroValue;
	UPROPERTY() bool bWorldOriginSet = false;
	/** Turbulence gusts (see FlightModelTurbulence.h): velocity (world, m/s) and air rotation (body, rad/s) */
	UPROPERTY() FVector GustVelocity = FVector::ZeroVector;
	UPROPERTY() FVector GustRates = FVector::ZeroVector;
	/** 0..1 per side: how far the brakes have stalled the wing. Stays up until the airflow is attached again. */
	UPROPERTY() float StallHoldLeft = 0.f;
	UPROPERTY() float StallHoldRight = 0.f;
	/** 0..1: energy of a wing hanging behind the pilot, released as a forward shoot */
	UPROPERTY() float ShootCharge = 0.f;
	/** Seconds left of a full frontal collapse after an unbraked shoot; then the wing reopens stalled */
	UPROPERTY() float FrontalTime = 0.f;
};

USTRUCT(BlueprintType)
struct FParagliderTelemetry
{
	GENERATED_BODY()

		UPROPERTY(BlueprintReadOnly, Category = "Paraglider") float IndicatedAirspeedKmh = 0.f;
	UPROPERTY(BlueprintReadOnly, Category = "Paraglider") float TrueAirspeedKmh = 0.f;
	/** Current gust speed (m/s) from Turbulence, e.g. for camera shake or wind sound */
	UPROPERTY(BlueprintReadOnly, Category = "Paraglider") float GustMs = 0.f;
	UPROPERTY(BlueprintReadOnly, Category = "Paraglider") float VarioMs = 0.f;
	UPROPERTY(BlueprintReadOnly, Category = "Paraglider") float AltitudeM = 0.f;
	/** Ground glide ratio (0 when climbing) */
	UPROPERTY(BlueprintReadOnly, Category = "Paraglider") float GlideRatio = 0.f;
	UPROPERTY(BlueprintReadOnly, Category = "Paraglider") float GLoad = 1.f;
	UPROPERTY(BlueprintReadOnly, Category = "Paraglider") float AngleOfAttackLeftDeg = 0.f;
	UPROPERTY(BlueprintReadOnly, Category = "Paraglider") float AngleOfAttackRightDeg = 0.f;
	UPROPERTY(BlueprintReadOnly, Category = "Paraglider") float StallLeft = 0.f;
	UPROPERTY(BlueprintReadOnly, Category = "Paraglider") float StallRight = 0.f;
	UPROPERTY(BlueprintReadOnly, Category = "Paraglider") float CollapseLeft = 0.f;
	UPROPERTY(BlueprintReadOnly, Category = "Paraglider") float CollapseRight = 0.f;
	UPROPERTY(BlueprintReadOnly, Category = "Paraglider") FRotator Rotation = FRotator::ZeroRotator;
};

UCLASS()
class COLAB_API UParagliderFlightModel : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/** Advances the simulation (sub-stepped at 120 Hz). Recalibrates automatically when Params change.
	 *  WindVelocity in cm/s world; thermals go in Z.
	 *  Turbulence 0..1 = gust strength (e.g. rotor score from the WindTurbulence textures); 0 = calm. */
	UFUNCTION(BlueprintCallable, Category = "Paraglider", meta = (WorldContext = "WorldContextObject"))
		static void StepParaglider(const UObject* WorldContextObject, const FParagliderParams& Params, const FParagliderInputs& Inputs,
			UPARAM(ref) FParagliderState& State, float DeltaTime, float TimeMultiplier, FVector WindVelocity, float Turbulence,
			FParagliderTelemetry& Telemetry);

	/** Creates a calibrated state flying straight ahead at trim speed. */
	UFUNCTION(BlueprintPure, Category = "Paraglider")
		static FParagliderState MakeParagliderState(const FParagliderParams& Params, FVector Location, FRotator Rotation);

	/** Built-in class values, e.g. as a starting point for a Custom class. */
	UFUNCTION(BlueprintPure, Category = "Paraglider")
		static FParagliderClassData GetParagliderClassPreset(EParagliderClass WingClass);

	/** Derived geometry and speeds for the current setup. */
	UFUNCTION(BlueprintPure, Category = "Paraglider")
		static FParagliderSpecs GetParagliderSpecs(const FParagliderParams& Params);

	UFUNCTION(BlueprintPure, Category = "Paraglider")
		static FTransform GetParagliderTransform(const FParagliderState& State);

	/**
	 * Converts the JSON string sent by the in-game menu (PGparam / savePGparam / main FLY) into paraglider params.
	 * Starts from BaseParams and overwrites only the fields present in the JSON.
	 * OutName is the wing name typed in the menu (empty if none).
	 * Returns false if the string is not valid JSON (OutParams = BaseParams then).
	 */
	UFUNCTION(BlueprintCallable, Category = "Paraglider")
		static bool ParagliderParamsFromJson(const FString& JsonString, const FParagliderParams& BaseParams,
			FParagliderParams& OutParams, FString& OutName);

	/** Same as ParagliderParamsFromJson, for C++ code that already has a parsed object. */
	static bool ParagliderParamsFromJsonObject(const TSharedPtr<FJsonObject>& Json, const FParagliderParams& BaseParams,
		FParagliderParams& OutParams, FString& OutName);
};