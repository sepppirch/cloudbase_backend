#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "SailplaneFlightModel.generated.h"

/** Pilot inputs. All normalized. */
USTRUCT(BlueprintType)
struct FSailplaneInputs
{
	GENERATED_BODY()

		/** -1 = stick full left, +1 = stick full right */
		UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sailplane", meta = (ClampMin = "-1", ClampMax = "1"))
		float StickRoll = 0.f;

	/** -1 = stick full forward (push), +1 = stick full back (pull) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sailplane", meta = (ClampMin = "-1", ClampMax = "1"))
		float StickPitch = 0.f;

	/** -1 = left pedal, +1 = right pedal */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sailplane", meta = (ClampMin = "-1", ClampMax = "1"))
		float Pedals = 0.f;

	/** 0 = retracted, 1 = fully extended */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sailplane", meta = (ClampMin = "0", ClampMax = "1"))
		float Airbrakes = 0.f;

	/** -1 = full nose-down trim (fast), +1 = full nose-up trim (slow) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sailplane", meta = (ClampMin = "-1", ClampMax = "1"))
		float Trim = 0.f;

	/** 0 = idle / off, 1 = full power */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sailplane", meta = (ClampMin = "0", ClampMax = "1"))
		float Throttle = 0.f;

	/** Pylon extended (only used when Params.bRetractableEngine is true) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sailplane")
		bool bEngineDeployed = false;
};

/** Aircraft definition. Defaults approximate a 15 m Standard Class glider. */
USTRUCT(BlueprintType)
struct FSailplaneParams
{
	GENERATED_BODY()

		// --- Mass & geometry ---
		UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Geometry") float MassKg = 400.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Geometry") float WingAreaM2 = 10.5f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Geometry") float WingSpanM = 15.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Geometry") float MeanChordM = 0.7f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Geometry") float OswaldEfficiency = 0.9f;
	/** Principal moments of inertia (kg*m^2): X = roll, Y = pitch, Z = yaw */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Geometry") FVector Inertia = FVector(1800.f, 700.f, 2500.f);

	// --- Lift / drag ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Aero") float CL0 = 0.3f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Aero") float CLAlpha = 5.7f;      // per rad
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Aero") float CLMax = 1.4f;        // stall blend centre
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Aero") float CLMin = -0.8f;       // negative stall
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Aero") float StallSharpness = 0.03f; // rad, blend width
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Aero") float CD0 = 0.010f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Aero") float CDBeta = 0.3f;       // sideslip drag per rad^2
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Aero") float CYBeta = -0.4f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Aero") float CYRudder = -0.1f;

	// --- Airbrakes ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Airbrakes") float CDAirbrake = 0.04f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Airbrakes") float AirbrakeLiftLoss = 0.1f; // fraction of CL
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Airbrakes") float CmAirbrake = 0.f;

	// --- Engine ---
	/** Static thrust at full throttle, sea level (N). 0 = pure glider. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Engine") float MaxStaticThrustN = 0.f;
	/** Airspeed at which the propeller stops producing thrust (linear fall-off) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Engine") float ZeroThrustSpeedKmh = 220.f;
	/** Height of the thrust line above the CG (m). Pylon ~1.0 (power pitches nose down), FES ~0. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Engine") float ThrustLineHeightM = 0.f;
	/** Pylon engine: thrust only when Inputs.bEngineDeployed, and the pylon adds drag when out */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Engine") bool bRetractableEngine = false;
	/** Extra drag coefficient of the extended pylon + propeller */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Engine", meta = (EditCondition = "bRetractableEngine"))
		float CDEngineDeployed = 0.012f;

	// --- Pitch (positive = nose up) ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pitch") float Cm0 = 0.117f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pitch") float CmAlpha = -2.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pitch") float CmQ = -35.f;
	/** Full back stick just reaches the stall */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pitch") float CmElevator = 0.34f;
	/** How much of the elevator travel the trim lever can command (0.3 = ~95-150 km/h) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pitch") float TrimAuthority = 0.3f;
	/**
	 * Damps the slow speed/pitch oscillation (phugoid) by pitching against flight-path changes.
	 * 0 = realistic (lightly damped, pilot has to fly it out), 0.5 = calm, >1 starts to fight pull inputs.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pitch", meta = (ClampMin = "0", ClampMax = "2"))
		float PhugoidDamping = 0.5f;
	/** Averaging time of the reference flight path (s); keep well above the phugoid period (~15 s) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pitch") float PhugoidTimeConstant = 15.f;

	// --- Roll (positive = right wing down) ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Roll") float ClBeta = -0.12f;   // dihedral effect
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Roll") float ClP = -0.6f;       // roll damping
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Roll") float ClPStalled = 0.2f; // autorotation when stalled (spins)
	/** Roll due to yaw rate (outer wing faster). Too high = spiral instability / overbanking. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Roll") float ClR = 0.06f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Roll") float ClAileron = 0.06f;

	// --- Yaw (positive = nose right) ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Yaw") float CnBeta = 0.09f;      // weathercock stability
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Yaw") float CnR = -0.10f;        // yaw damping
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Yaw") float CnP = -0.03f;        // adverse yaw from roll rate
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Yaw") float CnAileron = -0.008f; // adverse yaw from aileron
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Yaw") float CnRudder = 0.025f;

	// --- Environment ---
	/** Altitude (m MSL) that corresponds to world Z = 0 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Environment") float WorldOriginAltitudeM = 0.f;
};

/** Simulation state. Keep one per glider and pass it by reference each tick. */
USTRUCT(BlueprintType)
struct FSailplaneState
{
	GENERATED_BODY()

		/** World location (cm) */
		UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sailplane") FVector Location = FVector::ZeroVector;
	/** World velocity (cm/s) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sailplane") FVector Velocity = FVector::ZeroVector;
	/** Body angular velocity (rad/s), UE quaternion convention */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sailplane") FVector AngularVelocity = FVector::ZeroVector;
	/** Orientation (quaternion; avoids gimbal lock in loops). Use GetSailplaneTransform in BP. */
	UPROPERTY() FQuat Rotation = FQuat::Identity;
	/** Slow average of the air-relative flight path angle (rad), reference for the phugoid damper */
	UPROPERTY() float FlightPathReference = 0.f;
	/** World origin (rebasing) that Location is relative to; maintained by StepSailplane */
	UPROPERTY() FIntVector WorldOrigin = FIntVector::ZeroValue;
	UPROPERTY() bool bWorldOriginSet = false;
};

/** Read-only instrument values. */
USTRUCT(BlueprintType)
struct FSailplaneTelemetry
{
	GENERATED_BODY()

		UPROPERTY(BlueprintReadOnly, Category = "Sailplane") float IndicatedAirspeedKmh = 0.f;
	UPROPERTY(BlueprintReadOnly, Category = "Sailplane") float TrueAirspeedKmh = 0.f;
	UPROPERTY(BlueprintReadOnly, Category = "Sailplane") float VarioMs = 0.f;          // total vertical speed
	UPROPERTY(BlueprintReadOnly, Category = "Sailplane") float AltitudeM = 0.f;
	UPROPERTY(BlueprintReadOnly, Category = "Sailplane") float AngleOfAttackDeg = 0.f;
	UPROPERTY(BlueprintReadOnly, Category = "Sailplane") float SideslipDeg = 0.f;       // yaw string
	UPROPERTY(BlueprintReadOnly, Category = "Sailplane") float GLoad = 1.f;
	/** Aerodynamic L/D (excludes thrust) */
	UPROPERTY(BlueprintReadOnly, Category = "Sailplane") float LiftToDrag = 0.f;
	UPROPERTY(BlueprintReadOnly, Category = "Sailplane") float StallAmount = 0.f;       // 0..1
	/** Current propeller thrust (N) - drive engine sound / prop animation with this */
	UPROPERTY(BlueprintReadOnly, Category = "Sailplane") float ThrustN = 0.f;
	UPROPERTY(BlueprintReadOnly, Category = "Sailplane") FRotator Rotation = FRotator::ZeroRotator;
};

UCLASS()
class COLAB_API USailplaneFlightModel : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/**
	 * Advances the sailplane simulation (internally sub-stepped at 120 Hz).
	 * @param DeltaTime       Real frame time (s), e.g. Tick's DeltaSeconds.
	 * @param TimeMultiplier  1 = real time, 2/4/8 = accelerated, 0 = paused.
	 * @param WindVelocity    World wind in cm/s (not scaled by the multiplier). Thermals / ridge lift go in Z.
	 */
	UFUNCTION(BlueprintCallable, Category = "Sailplane", meta = (WorldContext = "WorldContextObject"))
		static void StepSailplane(const UObject* WorldContextObject, const FSailplaneParams& Params, const FSailplaneInputs& Inputs,
			UPARAM(ref) FSailplaneState& State, float DeltaTime, float TimeMultiplier, FVector WindVelocity,
			FSailplaneTelemetry& Telemetry);

	/** Creates a state flying straight along the given rotation's forward vector. */
	UFUNCTION(BlueprintPure, Category = "Sailplane")
		static FSailplaneState MakeSailplaneState(FVector Location, FRotator Rotation, float AirspeedKmh = 100.f);

	UFUNCTION(BlueprintPure, Category = "Sailplane")
		static FTransform GetSailplaneTransform(const FSailplaneState& State);
};