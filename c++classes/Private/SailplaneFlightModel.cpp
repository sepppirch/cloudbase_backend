#include "SailplaneFlightModel.h"
#include "FlightModelOrigin.h"
#include "FlightModelTurbulence.h"
#include "FlightModelJson.h"
#include "FlightModelGround.h"

namespace SailplaneFM
{
	constexpr float CmToM = 0.01f;
	constexpr float MToCm = 100.f;
	constexpr float Gravity = 9.80665f;
	constexpr float RhoSeaLevel = 1.225f;
	constexpr float MaxSubstep = 1.f / 120.f;
	constexpr float MaxRealDeltaTime = 0.1f;   // hitch protection, applied before the time multiplier
	constexpr float MaxTimeMultiplier = 16.f;

	float AirDensity(float AltitudeM)
	{
		return RhoSeaLevel * FMath::Exp(-FMath::Max(AltitudeM, 0.f) / 8500.f);
	}

	float Sigmoid(float X) { return 1.f / (1.f + FMath::Exp(-FMath::Clamp(X, -40.f, 40.f))); }

	/** Air-relative flight path angle (rad), + = climbing */
	float FlightPathAngle(const FVector& AirVelWorldMs)
	{
		const float Speed = AirVelWorldMs.Size();
		return Speed > 1.f ? FMath::Asin(FMath::Clamp(AirVelWorldMs.Z / Speed, -1.f, 1.f)) : 0.f;
	}

	struct FAeroResult
	{
		FVector ForceBody = FVector::ZeroVector;   // N, body frame (aero + thrust)
		FVector TorqueBody = FVector::ZeroVector;  // N*m, body frame (UE quat convention)
		float Airspeed = 0.f, Alpha = 0.f, Beta = 0.f, CL = 0.f, CD = 0.f, Stall = 0.f, Rho = RhoSeaLevel;
		float Thrust = 0.f;
	};

	bool EngineAvailable(const FSailplaneParams& P, const FSailplaneInputs& In)
	{
		return P.MaxStaticThrustN > 0.f && (!P.bRetractableEngine || In.bEngineDeployed);
	}

	/*
	 * Body axes are UE axes: X forward, Y right, Z up.
	 * For the UE math (FQuat / CrossProduct), positive angular velocity about
	 *   X = roll LEFT, Y = pitch DOWN, Z = yaw RIGHT.
	 * Aero coefficients use "pilot" signs (roll right, nose up, nose right = positive)
	 * and are converted at the boundary.
	 * FlightPathError = current air-relative flight path minus its slow average (phugoid damper input).
	 */
	FAeroResult ComputeAero(const FSailplaneParams& P, const FSailplaneInputs& In, const FQuat& Rot,
		const FVector& AirVelWorldMs, const FVector& OmegaBody, float AltitudeM, float FlightPathError)
	{
		FAeroResult R;
		R.Rho = AirDensity(AltitudeM);

		const FVector Vb = Rot.UnrotateVector(AirVelWorldMs);
		const float V = Vb.Size();
		R.Airspeed = V;

		// --- Propeller thrust (works at standstill too): linear fall-off with airspeed, scales with density ---
		if (EngineAvailable(P, In))
		{
			const float ZeroThrustSpeed = FMath::Max(P.ZeroThrustSpeedKmh / 3.6f, 1.f);
			const float SpeedFactor = FMath::Clamp(1.f - FMath::Max(Vb.X, 0.f) / ZeroThrustSpeed, 0.f, 1.f);
			R.Thrust = FMath::Clamp(In.Throttle, 0.f, 1.f) * P.MaxStaticThrustN * SpeedFactor * (R.Rho / RhoSeaLevel);

			const FVector ThrustForce(R.Thrust, 0.f, 0.f);
			R.ForceBody += ThrustForce;
			// Thrust line above the CG -> nose-down moment (+Y in UE convention)
			R.TorqueBody += FVector::CrossProduct(FVector(0.f, 0.f, P.ThrustLineHeightM), ThrustForce);
		}

		if (V < 0.5f)
		{
			return R;
		}

		const FVector U = Vb / V;                                          // airflow direction (body)
		const float Alpha = FMath::Atan2(-Vb.Z, Vb.X);                     // + = nose above flight path
		const float Beta = FMath::Asin(FMath::Clamp(Vb.Y / V, -1.f, 1.f)); // + = relative wind from the right
		R.Alpha = Alpha;
		R.Beta = Beta;

		// --- Controls ---
		const float Elevator = FMath::Clamp(In.StickPitch + In.Trim * P.TrimAuthority, -1.f, 1.f);
		const float Aileron = FMath::Clamp(In.StickRoll, -1.f, 1.f);
		const float Rudder = FMath::Clamp(In.Pedals, -1.f, 1.f);
		const float Brakes = FMath::Clamp(In.Airbrakes, 0.f, 1.f);

		// --- Lift with smooth stall (linear -> flat-plate blend) ---
		const float CLLinear = P.CL0 + P.CLAlpha * Alpha;
		const float CLFlatPlate = FMath::Sin(2.f * Alpha);
		const float StallAlphaPos = (P.CLMax - P.CL0) / P.CLAlpha;
		const float StallAlphaNeg = (P.CLMin - P.CL0) / P.CLAlpha;
		const float W = FMath::Max(P.StallSharpness, 0.001f);
		const float Stall = FMath::Max(Sigmoid((Alpha - StallAlphaPos) / W), Sigmoid((StallAlphaNeg - Alpha) / W));
		R.Stall = Stall;

		float CL = FMath::Lerp(CLLinear, CLFlatPlate, Stall);
		CL *= (1.f - P.AirbrakeLiftLoss * Brakes);

		// --- Drag ---
		const float AspectRatio = FMath::Square(P.WingSpanM) / P.WingAreaM2;
		const float K = 1.f / (PI * P.OswaldEfficiency * AspectRatio);
		const float SinA = FMath::Sin(Alpha);
		const float EngineDrag = (P.bRetractableEngine && In.bEngineDeployed) ? P.CDEngineDeployed : 0.f;
		const float CD = P.CD0
			+ K * CL * CL
			+ P.CDAirbrake * Brakes
			+ EngineDrag
			+ P.CDBeta * Beta * Beta
			+ Stall * 1.2f * SinA * SinA;

		const float CY = P.CYBeta * Beta + P.CYRudder * Rudder;
		R.CL = CL;
		R.CD = CD;

		// --- Forces (body frame) ---
		const float QS = 0.5f * R.Rho * V * V * P.WingAreaM2;
		const FVector LiftDir = FVector::CrossProduct(U, FVector::RightVector).GetSafeNormal();
		R.ForceBody += (LiftDir * CL - U * CD + FVector(0.f, CY, 0.f)) * QS;

		// --- Rates in pilot convention, non-dimensionalised ---
		const float RollRate = -OmegaBody.X;  // + = right wing down
		const float PitchRate = -OmegaBody.Y; // + = nose up
		const float YawRate = OmegaBody.Z;    // + = nose right
		const float PHat = RollRate * P.WingSpanM / (2.f * V);
		const float QHat = PitchRate * P.MeanChordM / (2.f * V);
		const float RHat = YawRate * P.WingSpanM / (2.f * V);

		// Roll damping turns into autorotation when stalled -> spins / wing drop.
		// Autorotation is self-limiting: it drives the roll up to SpinRateLimit (p*b/2V),
		// beyond that the down-going wing unstalls and it damps again.
		const float SpinLimit = FMath::Max(P.SpinRateLimit, 0.01f);
		const float ClPAuto = P.ClPStalled * (1.f - FMath::Abs(PHat) / SpinLimit);
		const float ClPEff = FMath::Lerp(P.ClP, ClPAuto, Stall);

		const float Cl = P.ClBeta * Beta + ClPEff * PHat + P.ClR * RHat + P.ClAileron * Aileron;
		const float Cm = P.Cm0 + P.CmAlpha * Alpha + P.CmQ * QHat + P.CmElevator * Elevator + P.CmAirbrake * Brakes
			- P.PhugoidDamping * FlightPathError; // climbing above the average path -> nose down, and vice versa
		const float Cn = P.CnBeta * Beta + P.CnR * RHat + P.CnP * PHat + P.CnAileron * Aileron + P.CnRudder * Rudder;

		const float RollMoment = Cl * QS * P.WingSpanM;
		const float PitchMoment = Cm * QS * P.MeanChordM;
		const float YawMoment = Cn * QS * P.WingSpanM;

		// Back to UE quaternion convention
		R.TorqueBody += FVector(-RollMoment, -PitchMoment, YawMoment);
		return R;
	}

	constexpr int32 NumGear = 5;
	enum EGearPoint { MainWheel = 0, TailWheel, NoseSkid, RightTip, LeftTip };

	void BuildGear(const FSailplaneParams& P, FlightModelGround::FContactPoint (&Gear)[NumGear])
	{
		const float Zeta = FMath::Clamp(P.GearDampingRatio, 0.05f, 2.f);
		const float TipY = FMath::Max(P.WingSpanM, 1.f) * 0.5f * 0.98f;
		auto Wheel = [&](FlightModelGround::FContactPoint& C, const FVector& Pos, float K, float Brake)
		{
			C.BodyM = Pos;
			C.Stiffness = K;
			C.DampingRatio = Zeta;
			C.bWheel = true;
			C.Friction = P.RollingFriction;
			C.SideFriction = P.WheelSideFriction;
			C.BrakeFriction = Brake;
		};
		auto Skid = [&](FlightModelGround::FContactPoint& C, const FVector& Pos)
		{
			C.BodyM = Pos;
			C.Stiffness = P.SkidStiffness;
			C.DampingRatio = Zeta;
			C.bWheel = false;
			C.Friction = P.SkidFriction;
		};
		Wheel(Gear[MainWheel], P.MainWheelPositionM, P.MainWheelStiffness, P.WheelBrakeFriction);
		Wheel(Gear[TailWheel], P.TailWheelPositionM, P.TailWheelStiffness, 0.f);
		Skid(Gear[NoseSkid], P.NoseSkidPositionM);
		Skid(Gear[RightTip], FVector(0.f, TipY, P.WingTipHeightM));
		Skid(Gear[LeftTip], FVector(0.f, -TipY, P.WingTipHeightM));
	}
}

void USailplaneFlightModel::StepSailplane(const UObject* WorldContextObject, const FSailplaneParams& Params, const FSailplaneInputs& Inputs,
	FSailplaneState& State, float DeltaTime, float TimeMultiplier, FVector WindVelocity, float Turbulence,
	FSailplaneTelemetry& Telemetry)
{
	// Follow world origin rebasing before anything uses State.Location
	FlightModelOrigin::Track(WorldContextObject, State.Location, State.WorldOrigin, State.bWorldOriginSet);

	using namespace SailplaneFM;

	// Clamp the real frame time (hitches) first, then accelerate.
	// Velocities (incl. wind) are NOT scaled - only more simulated time passes per frame.
	const float SimDeltaTime = FMath::Clamp(DeltaTime, 0.f, MaxRealDeltaTime)
		* FMath::Clamp(TimeMultiplier, 0.f, MaxTimeMultiplier);
	if (SimDeltaTime <= 0.f || Params.MassKg <= 0.f)
	{
		return; // paused or invalid
	}

	// Fixed ~120 Hz physics regardless of frame rate and time multiplier
	const int32 Steps = FMath::Max(1, FMath::CeilToInt(SimDeltaTime / MaxSubstep));
	const float H = SimDeltaTime / Steps;
	const float PathBlend = 1.f - FMath::Exp(-H / FMath::Max(Params.PhugoidTimeConstant, 1.f));

	const FVector WindMs = WindVelocity * CmToM;
	const FVector Inertia(
		FMath::Max(Params.Inertia.X, 1.f),
		FMath::Max(Params.Inertia.Y, 1.f),
		FMath::Max(Params.Inertia.Z, 1.f));

	FVector VelMs = State.Velocity * CmToM;
	FVector Omega = State.AngularVelocity;
	FVector Gust = State.GustVelocity;
	FVector GustRates = State.GustRates;
	FQuat Rot = State.Rotation.GetNormalized();
	float PathReference = State.FlightPathReference;
	FAeroResult Aero;

	// --- Ground: one trace under the CG per frame; contact points are only traced when it is close ---
	const FlightModelGround::FQuery Ground = FlightModelGround::MakeQuery(WorldContextObject, Params.GroundTraceChannel);
	FlightModelGround::FContactPoint Gear[NumGear];
	BuildGear(Params, Gear);
	float HeightAboveGroundM = -1.f;
	bool bNearGround = false;
	{
		const float ReachCm = 1000.f + VelMs.Size() * SimDeltaTime * MToCm;
		FVector GroundCm, GroundNormal;
		if (FlightModelGround::Trace(Ground, State.Location, 200.f, ReachCm, GroundCm, GroundNormal))
		{
			bNearGround = true;
			HeightAboveGroundM = FMath::Max((State.Location.Z - GroundCm.Z) * CmToM, 0.f);
		}
	}
	const float WheelBrake = FMath::Max(FMath::Clamp(Inputs.WheelBrake, 0.f, 1.f),
		Params.bAirbrakesBrakeWheel ? FMath::Clamp((Inputs.Airbrakes - 0.8f) / 0.2f, 0.f, 1.f) : 0.f);
	bool bWasOnGround = State.bOnGround;
	uint32 TouchingMask = 0;
	float MaxGearForceN = 0.f;

	for (int32 i = 0; i < Steps; ++i)
	{
		const float AltitudeM = FlightModelOrigin::AbsoluteHeightM(State.Location, State.WorldOrigin) + Params.WorldOriginAltitudeM;
		FlightModelTurbulence::Step(Turbulence, (VelMs - WindMs - Gust).Size(), H, Params.WingSpanM, Gust, GustRates);
		const FVector AirVel = VelMs - WindMs - Gust;

		// Phugoid damper: compare the flight path with its slow average
		const float PathAngle = FlightPathAngle(AirVel);
		PathReference += (PathAngle - PathReference) * PathBlend;

		Aero = ComputeAero(Params, Inputs, Rot, AirVel, Omega - GustRates, AltitudeM, PathAngle - PathReference);

		// Ground contact (wheels, skids, wingtips)
		FlightModelGround::FContactResult Contact;
		if (bNearGround)
		{
			Contact = FlightModelGround::Compute(Ground, Gear, NumGear, State.Location, Rot, VelMs, Omega,
				Params.MassKg, Inertia, WheelBrake, H);
		}
		TouchingMask = Contact.TouchingMask;
		MaxGearForceN = FMath::Max(MaxGearForceN, Contact.ForceWorld.Size());
		if (TouchingMask != 0 && !bWasOnGround)
		{
			State.TouchdownSinkMs = -VelMs.Z;
			State.TouchdownBankDeg = Rot.Rotator().Roll;
		}
		bWasOnGround = TouchingMask != 0;

		// Linear (semi-implicit Euler)
		const FVector ExternalForce = Rot.RotateVector(Aero.ForceBody) + FVector(0.f, 0.f, -Gravity * Params.MassKg);
		VelMs += (ExternalForce + Contact.ForceWorld) / Params.MassKg * H;

		// Angular: I*w' = T - w x (I*w)
		const FVector IOmega = Omega * Inertia;
		const FVector OmegaDot = (Aero.TorqueBody + Contact.TorqueBody - FVector::CrossProduct(Omega, IOmega)) / Inertia;
		Omega += OmegaDot * H;

		// Stand still when parked (before the position update, or it creeps)
		FlightModelGround::ApplyStiction(Contact, ExternalForce, H, VelMs, Omega);
		State.Location += VelMs * H * MToCm;

		const float AngSpeed = Omega.Size();
		if (AngSpeed > KINDA_SMALL_NUMBER)
		{
			Rot = Rot * FQuat(Omega / AngSpeed, AngSpeed * H); // body-frame rotation
			Rot.Normalize();
		}
	}

	State.Velocity = VelMs * MToCm;
	State.AngularVelocity = Omega;
	State.GustVelocity = Gust;
	State.GustRates = GustRates;
	State.Rotation = Rot;
	State.FlightPathReference = PathReference;
	State.bOnGround = TouchingMask != 0;

	// --- Telemetry (per simulated second) ---
	const float AltitudeM = FlightModelOrigin::AbsoluteHeightM(State.Location, State.WorldOrigin) + Params.WorldOriginAltitudeM;
	const FVector AeroForceBody = Aero.ForceBody - FVector(Aero.Thrust, 0.f, 0.f);
	Telemetry.TrueAirspeedKmh = Aero.Airspeed * 3.6f;
	Telemetry.GustMs = Gust.Size();
	Telemetry.IndicatedAirspeedKmh = Aero.Airspeed * FMath::Sqrt(Aero.Rho / RhoSeaLevel) * 3.6f;
	Telemetry.VarioMs = VelMs.Z;
	Telemetry.AltitudeM = AltitudeM;
	Telemetry.AngleOfAttackDeg = FMath::RadiansToDegrees(Aero.Alpha);
	Telemetry.SideslipDeg = FMath::RadiansToDegrees(Aero.Beta);
	Telemetry.GLoad = AeroForceBody.Z / (Params.MassKg * Gravity);
	Telemetry.LiftToDrag = Aero.CD > KINDA_SMALL_NUMBER ? Aero.CL / Aero.CD : 0.f;
	Telemetry.StallAmount = Aero.Stall;
	Telemetry.ThrustN = Aero.Thrust;
	Telemetry.Rotation = Rot.Rotator();
	Telemetry.bOnGround = State.bOnGround;
	Telemetry.bMainWheelOnGround = (TouchingMask & (1u << MainWheel)) != 0;
	Telemetry.bWingTipOnGround = (TouchingMask & ((1u << RightTip) | (1u << LeftTip))) != 0;
	Telemetry.HeightAboveGroundM = HeightAboveGroundM;
	Telemetry.GroundSpeedKmh = FVector(VelMs.X, VelMs.Y, 0.f).Size() * 3.6f;
	Telemetry.GearLoadG = MaxGearForceN / (Params.MassKg * Gravity);
	Telemetry.TouchdownSinkMs = State.TouchdownSinkMs;
	Telemetry.TouchdownBankDeg = State.TouchdownBankDeg;
}

FSailplaneState USailplaneFlightModel::MakeSailplaneState(FVector Location, FRotator Rotation, float AirspeedKmh)
{
	FSailplaneState S;
	S.Location = Location;
	S.Rotation = Rotation.Quaternion();
	S.Velocity = S.Rotation.GetForwardVector() * (AirspeedKmh / 3.6f) * SailplaneFM::MToCm;
	S.AngularVelocity = FVector::ZeroVector;
	S.FlightPathReference = SailplaneFM::FlightPathAngle(S.Velocity * SailplaneFM::CmToM);
	return S;
}

FTransform USailplaneFlightModel::GetSailplaneTransform(const FSailplaneState& State)
{
	return FTransform(State.Rotation, State.Location);
}

bool USailplaneFlightModel::SailplaneParamsFromJson(const FString& JsonString, const FSailplaneParams& BaseParams,
	FSailplaneParams& OutParams, FString& OutName)
{
	TSharedPtr<FJsonObject> Json;
	if (!FlightModelJson::Parse(JsonString, Json, TEXT("SailplaneParamsFromJson")))
	{
		OutParams = BaseParams;
		OutName.Reset();
		return false;
	}
	return SailplaneParamsFromJsonObject(Json, BaseParams, OutParams, OutName);
}

bool USailplaneFlightModel::SailplaneParamsFromJsonObject(const TSharedPtr<FJsonObject>& InJson, const FSailplaneParams& BaseParams,
	FSailplaneParams& OutParams, FString& OutName)
{
	using namespace FlightModelJson;

	OutParams = BaseParams;
	OutName.Reset();
	if (!InJson.IsValid())
	{
		return false;
	}

	const TSharedPtr<FJsonObject> Json = Section(InJson, TEXT("sailplane"));
	Json->TryGetStringField(TEXT("Name"), OutName);
	Json->TryGetStringField(TEXT("TextureName"), OutParams.TextureName); // missing: keep BaseParams' texture

	// Ranges match the sliders in the task designer (UI/taskcreator.html); generated by aircraft_setup.py
	ReadFloat(Json, TEXT("MassKg"),               OutParams.MassKg,               200.0f, 850.0f);
	ReadFloat(Json, TEXT("WingAreaM2"),           OutParams.WingAreaM2,           8.0f, 20.0f);
	ReadFloat(Json, TEXT("WingSpanM"),            OutParams.WingSpanM,            10.0f, 30.0f);
	ReadFloat(Json, TEXT("TrimAuthority"),        OutParams.TrimAuthority,        0.0f, 1.0f);
	ReadFloat(Json, TEXT("PhugoidDamping"),       OutParams.PhugoidDamping,       0.0f, 2.0f);
	ReadFloat(Json, TEXT("MaxStaticThrustN"),     OutParams.MaxStaticThrustN,     0.0f, 3000.0f);
	ReadBool(Json, TEXT("bRetractableEngine"), OutParams.bRetractableEngine);
	ReadFloat(Json, TEXT("MeanChordM"),           OutParams.MeanChordM,           0.4f, 1.5f);
	ReadFloat(Json, TEXT("OswaldEfficiency"),     OutParams.OswaldEfficiency,     0.6f, 1.0f);
	ReadVector(Json, TEXT("Inertia"), OutParams.Inertia,
		FVector(500.0f, 200.0f, 500.0f), FVector(8000.0f, 3000.0f, 10000.0f));
	ReadFloat(Json, TEXT("CL0"),                  OutParams.CL0,                  0.0f, 0.8f);
	ReadFloat(Json, TEXT("CLAlpha"),              OutParams.CLAlpha,              4.0f, 6.5f);
	ReadFloat(Json, TEXT("CLMax"),                OutParams.CLMax,                0.9f, 2.0f);
	ReadFloat(Json, TEXT("CLMin"),                OutParams.CLMin,                -1.5f, -0.3f);
	ReadFloat(Json, TEXT("StallSharpness"),       OutParams.StallSharpness,       0.005f, 0.1f);
	ReadFloat(Json, TEXT("CD0"),                  OutParams.CD0,                  0.005f, 0.03f);
	ReadFloat(Json, TEXT("CDBeta"),               OutParams.CDBeta,               0.0f, 1.0f);
	ReadFloat(Json, TEXT("CYBeta"),               OutParams.CYBeta,               -1.0f, 0.0f);
	ReadFloat(Json, TEXT("CYRudder"),             OutParams.CYRudder,             -0.3f, 0.0f);
	ReadFloat(Json, TEXT("CDAirbrake"),           OutParams.CDAirbrake,           0.0f, 0.15f);
	ReadFloat(Json, TEXT("AirbrakeLiftLoss"),     OutParams.AirbrakeLiftLoss,     0.0f, 0.5f);
	ReadFloat(Json, TEXT("CmAirbrake"),           OutParams.CmAirbrake,           -0.05f, 0.05f);
	ReadFloat(Json, TEXT("ZeroThrustSpeedKmh"),   OutParams.ZeroThrustSpeedKmh,   100.0f, 350.0f);
	ReadFloat(Json, TEXT("ThrustLineHeightM"),    OutParams.ThrustLineHeightM,    -0.5f, 1.5f);
	ReadFloat(Json, TEXT("CDEngineDeployed"),     OutParams.CDEngineDeployed,     0.0f, 0.05f);
	ReadFloat(Json, TEXT("Cm0"),                  OutParams.Cm0,                  0.0f, 0.3f);
	ReadFloat(Json, TEXT("CmAlpha"),              OutParams.CmAlpha,              -4.0f, -0.5f);
	ReadFloat(Json, TEXT("CmQ"),                  OutParams.CmQ,                  -80.0f, -5.0f);
	ReadFloat(Json, TEXT("CmElevator"),           OutParams.CmElevator,           0.1f, 0.8f);
	ReadFloat(Json, TEXT("PhugoidTimeConstant"),  OutParams.PhugoidTimeConstant,  5.0f, 40.0f);
	ReadFloat(Json, TEXT("ClBeta"),               OutParams.ClBeta,               -0.3f, 0.0f);
	ReadFloat(Json, TEXT("ClP"),                  OutParams.ClP,                  -1.5f, -0.1f);
	ReadFloat(Json, TEXT("ClPStalled"),           OutParams.ClPStalled,           -0.5f, 0.5f);
	ReadFloat(Json, TEXT("SpinRateLimit"),        OutParams.SpinRateLimit,        0.05f, 1.0f);
	ReadFloat(Json, TEXT("ClR"),                  OutParams.ClR,                  0.0f, 0.2f);
	ReadFloat(Json, TEXT("ClAileron"),            OutParams.ClAileron,            0.01f, 0.15f);
	ReadFloat(Json, TEXT("CnBeta"),               OutParams.CnBeta,               0.0f, 0.2f);
	ReadFloat(Json, TEXT("CnR"),                  OutParams.CnR,                  -0.3f, -0.01f);
	ReadFloat(Json, TEXT("CnP"),                  OutParams.CnP,                  -0.1f, 0.05f);
	ReadFloat(Json, TEXT("CnAileron"),            OutParams.CnAileron,            -0.03f, 0.01f);
	ReadFloat(Json, TEXT("CnRudder"),             OutParams.CnRudder,             0.0f, 0.06f);
	ReadFloat(Json, TEXT("WorldOriginAltitudeM"), OutParams.WorldOriginAltitudeM, -500.0f, 5000.0f);
	ReadVector(Json, TEXT("MainWheelPositionM"), OutParams.MainWheelPositionM,
		FVector(-1.0f, 0.0f, -1.5f), FVector(1.0f, 0.0f, 0.0f));
	ReadVector(Json, TEXT("TailWheelPositionM"), OutParams.TailWheelPositionM,
		FVector(-8.0f, 0.0f, -1.5f), FVector(-2.0f, 0.0f, 0.5f));
	ReadVector(Json, TEXT("NoseSkidPositionM"), OutParams.NoseSkidPositionM,
		FVector(0.0f, 0.0f, -1.5f), FVector(4.0f, 0.0f, 0.5f));
	ReadFloat(Json, TEXT("WingTipHeightM"),       OutParams.WingTipHeightM,       -0.5f, 1.5f);
	ReadFloat(Json, TEXT("MainWheelStiffness"),   OutParams.MainWheelStiffness,   10000.0f, 300000.0f);
	ReadFloat(Json, TEXT("TailWheelStiffness"),   OutParams.TailWheelStiffness,   5000.0f, 150000.0f);
	ReadFloat(Json, TEXT("SkidStiffness"),        OutParams.SkidStiffness,        5000.0f, 100000.0f);
	ReadFloat(Json, TEXT("GearDampingRatio"),     OutParams.GearDampingRatio,     0.1f, 1.5f);
	ReadFloat(Json, TEXT("RollingFriction"),      OutParams.RollingFriction,      0.01f, 0.2f);
	ReadFloat(Json, TEXT("WheelSideFriction"),    OutParams.WheelSideFriction,    0.1f, 1.5f);
	ReadFloat(Json, TEXT("WheelBrakeFriction"),   OutParams.WheelBrakeFriction,   0.0f, 1.0f);
	ReadFloat(Json, TEXT("SkidFriction"),         OutParams.SkidFriction,         0.1f, 1.2f);
	ReadBool(Json, TEXT("bAirbrakesBrakeWheel"), OutParams.bAirbrakesBrakeWheel);
	return true;
}
