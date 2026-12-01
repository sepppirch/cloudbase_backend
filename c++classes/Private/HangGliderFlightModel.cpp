#include "HangGliderFlightModel.h"
#include "FlightModelOrigin.h"

namespace HangGliderFM
{
	constexpr float CmToM = 0.01f;
	constexpr float MToCm = 100.f;
	constexpr float Gravity = 9.80665f;
	constexpr float RhoSeaLevel = 1.225f;
	constexpr float MaxSubstep = 1.f / 120.f;
	constexpr float MaxRealDeltaTime = 0.1f;
	constexpr float MaxTimeMultiplier = 16.f;

	float Rad(float Deg) { return FMath::DegreesToRadians(Deg); }

	float Sigmoid(float X)
	{
		X = FMath::Clamp(X, -40.f, 40.f);
		return 1.f / (1.f + FMath::Exp(-X));
	}

	float AirDensity(float AltitudeM)
	{
		return RhoSeaLevel * FMath::Exp(-FMath::Max(AltitudeM, 0.f) / 8500.f);
	}

	/** Everything derived from the performance targets. Cheap - recomputed every step. */
	struct FCalib
	{
		float Mass = 0.f, Weight = 0.f, Chord = 0.f;
		float LiftSlope = 0.f, ZeroLiftAlpha = 0.f, CD0 = 0.f, K = 0.f;
		float StallAlpha = 0.f, TrimAlpha = 0.f, FastAlpha = 0.f, PushAlpha = 0.f;
		float RollControl = 0.f;
	};

	FCalib Calibrate(const FHangGliderParams& P)
	{
		FCalib C;
		const float S = FMath::Max(P.WingAreaM2, 1.f);
		const float Span = FMath::Max(P.WingSpanM, 1.f);
		C.Mass = FMath::Max(P.PilotWeightKg + P.GliderMassKg, 10.f);
		C.Weight = C.Mass * Gravity;
		C.Chord = S / Span;

		const float AspectRatio = Span * Span / S;
		C.LiftSlope = 0.85f * 2.f * PI * AspectRatio / (AspectRatio + 2.f);
		C.ZeroLiftAlpha = Rad(P.ZeroLiftAlphaDeg);

		// Parabolic polar from best glide ratio + speed
		const float E = FMath::Max(P.BestGlideRatio, 1.f);
		const float VBest = FMath::Max(P.BestGlideSpeedKmh / 3.6f, 3.f);
		const float GammaBest = FMath::Atan(1.f / E);
		const float CLBest = 2.f * C.Weight * FMath::Cos(GammaBest) / (RhoSeaLevel * VBest * VBest * S);
		C.CD0 = CLBest / (2.f * E);
		C.K = 1.f / (2.f * E * CLBest);

		auto SteadyCL = [&](float V)
		{
			float Gamma = 0.f, CL = 0.f;
			for (int32 i = 0; i < 8; ++i)
			{
				CL = 2.f * C.Weight * FMath::Cos(Gamma) / (RhoSeaLevel * V * V * S);
				Gamma = FMath::Atan((C.CD0 + C.K * CL * CL) / CL);
			}
			return CL;
		};

		const float Width = Rad(FMath::Max(P.StallSharpnessDeg, 0.1f));
		const float VStall = FMath::Max(P.StallSpeedKmh / 3.6f, 2.f);
		const float CLMax = 2.f * C.Weight / (RhoSeaLevel * VStall * VStall * S);
		C.StallAlpha = C.ZeroLiftAlpha + CLMax / C.LiftSlope + 1.2f * Width; // sigmoid centre just past linear CLmax

		const float VTrim = FMath::Max(P.TrimSpeedKmh / 3.6f, VStall * 1.05f);
		const float VFast = FMath::Max(P.MaxSpeedKmh / 3.6f, VTrim);
		C.TrimAlpha = C.ZeroLiftAlpha + SteadyCL(VTrim) / C.LiftSlope;
		C.FastAlpha = C.ZeroLiftAlpha + SteadyCL(VFast) / C.LiftSlope;
		C.PushAlpha = C.StallAlpha + Rad(P.PushOutMarginDeg);

		C.RollControl = FMath::Abs(P.RollDamping) * Rad(P.MaxRollRateDegS) * Span / (2.f * VTrim);
		return C;
	}

	struct FAeroResult
	{
		FVector Force = FVector::ZeroVector;  // N, body
		FVector Torque = FVector::ZeroVector; // N*m, body, UE quaternion convention
		float Airspeed = 0.f, Alpha = 0.f, Beta = 0.f, Stall = 0.f;
		float LoadFactor = 1.f, WeightShift = 1.f, DrogueDrag = 0.f;
	};

	/*
	 * Body: X = keel forward, Y = right, Z = up. Origin = hang point (pilot swings freely below it,
	 * so the pilot acts as a point mass here and steers by shifting the CG = weight-shift moments).
	 * Positive angular velocity about X = roll LEFT, Y = pitch DOWN, Z = yaw RIGHT (UE quaternion math).
	 */
	FAeroResult ComputeAero(const FHangGliderParams& P, const FCalib& C, const FHangGliderInputs& In,
		const FQuat& Rot, const FVector& AirVelWorldMs, const FVector& Omega, float DrogueOpen, float Rho)
	{
		FAeroResult R;
		const FVector Vb = Rot.UnrotateVector(AirVelWorldMs);
		const float V = Vb.Size();
		R.Airspeed = V;
		if (V < 0.5f)
		{
			return R;
		}

		const FVector U = Vb / V;
		const float Alpha = FMath::Atan2(-Vb.Z, Vb.X);
		const float Beta = FMath::Asin(FMath::Clamp(Vb.Y / V, -1.f, 1.f));
		const float AlphaPost = FMath::Clamp(Alpha, -HALF_PI, HALF_PI);
		R.Alpha = Alpha;
		R.Beta = Beta;

		// --- Lift / drag with smooth stall ---
		const float Width = Rad(FMath::Max(P.StallSharpnessDeg, 0.1f));
		const float Stall = FMath::Max(Sigmoid((Alpha - C.StallAlpha) / Width), Sigmoid((-C.StallAlpha - Alpha) / Width));
		R.Stall = Stall;

		const float SinPost = FMath::Sin(AlphaPost);
		const float CL = FMath::Lerp(C.LiftSlope * (Alpha - C.ZeroLiftAlpha), P.PostStallCL * FMath::Sin(2.f * AlphaPost), Stall);
		const float CD = C.CD0 + C.K * CL * CL + Stall * P.PostStallCD * SinPost * SinPost;
		const float CY = P.SideForce * Beta;

		const float QS = 0.5f * Rho * V * V * FMath::Max(P.WingAreaM2, 1.f);
		const FVector LiftDir = FVector::CrossProduct(U, FVector::RightVector);
		R.Force = (LiftDir * CL - U * CD + FVector(0.f, CY, 0.f)) * QS;

		// --- Drogue: drag along the airflow ---
		R.DrogueDrag = 0.5f * Rho * V * V * P.DrogueDragAreaM2 * DrogueOpen;
		R.Force -= U * R.DrogueDrag;

		// --- Weight shift fades when the wing is unloaded (pilot floats in the harness) ---
		R.LoadFactor = R.Force.Z / C.Weight;
		R.WeightShift = FMath::SmoothStep(0.f, FMath::Max(P.WeightShiftMinG, 0.05f), R.LoadFactor);

		// Bar position -> commanded angle of attack (push out = slower, pull in = faster)
		const float Bar = FMath::Clamp(In.Pitch, -1.f, 1.f);
		const float CmdAlpha = Bar >= 0.f
			? FMath::Lerp(C.TrimAlpha, C.PushAlpha, Bar)
			: FMath::Lerp(C.TrimAlpha, C.FastAlpha, -Bar);

		// --- Moments ---
		const float Vr = FMath::Max(V, 5.f);
		const float Span = P.WingSpanM;
		const float RollRate = -Omega.X;  // + = right wing down
		const float PitchRate = -Omega.Y; // + = nose up
		const float YawRate = Omega.Z;    // + = nose right
		const float PHat = RollRate * Span / (2.f * Vr);
		const float QHat = PitchRate * C.Chord / (2.f * Vr);
		const float RHat = YawRate * Span / (2.f * Vr);

		const float ClP = FMath::Lerp(P.RollDamping, P.StalledRollDamping, Stall);
		const float Cl = P.DihedralEffect * Beta + ClP * PHat + P.RollFromYawRate * RHat
			+ R.WeightShift * C.RollControl * FMath::Clamp(In.Roll, -1.f, 1.f);
		const float Cm = P.PitchStability * FMath::Sin(Alpha - C.TrimAlpha)
			+ R.WeightShift * FMath::Abs(P.PitchStability) * FMath::Sin(CmdAlpha - C.TrimAlpha)
			+ P.PitchDamping * QHat;
		const float Cn = P.YawStability * Beta + P.YawDamping * RHat + P.AdverseYaw * PHat;

		// Drogue pulls the pilot back -> CG aft -> nose up (-Y in UE convention)
		const float DroguePitch = R.DrogueDrag * P.PilotHangDepthM;

		R.Torque = FVector(-Cl * QS * Span, -Cm * QS * C.Chord - DroguePitch, Cn * QS * Span);
		return R;
	}
}

void UHangGliderFlightModel::StepHangGlider(const UObject* WorldContextObject, const FHangGliderParams& Params, const FHangGliderInputs& Inputs,
	FHangGliderState& State, float DeltaTime, float TimeMultiplier, FVector WindVelocity,
	FHangGliderTelemetry& Telemetry)
{
	// Follow world origin rebasing before anything uses State.Location
	FlightModelOrigin::Track(WorldContextObject, State.Location, State.WorldOrigin, State.bWorldOriginSet);

	using namespace HangGliderFM;

	const float SimDeltaTime = FMath::Clamp(DeltaTime, 0.f, MaxRealDeltaTime)
		* FMath::Clamp(TimeMultiplier, 0.f, MaxTimeMultiplier);
	if (SimDeltaTime <= 0.f)
	{
		return; // paused
	}

	const FCalib Cal = Calibrate(Params);
	const int32 Steps = FMath::Max(1, FMath::CeilToInt(SimDeltaTime / MaxSubstep));
	const float H = SimDeltaTime / Steps;

	const FVector WindMs = WindVelocity * CmToM;
	const FVector Inertia(
		FMath::Max(Params.Inertia.X, 1.f),
		FMath::Max(Params.Inertia.Y, 1.f),
		FMath::Max(Params.Inertia.Z, 1.f));

	const float DrogueTarget = Inputs.bDeployDrogue ? 1.f : 0.f;
	const float DrogueTau = (DrogueTarget > State.DrogueOpen) ? Params.DrogueOpenTime : Params.DrogueCollapseTime;
	const float DrogueBlend = DrogueTau > KINDA_SMALL_NUMBER ? 1.f - FMath::Exp(-H / DrogueTau) : 1.f;

	FVector VelMs = State.Velocity * CmToM;
	FVector Omega = State.AngularVelocity;
	FQuat Rot = State.Rotation.GetNormalized();
	float Drogue = FMath::Clamp(State.DrogueOpen, 0.f, 1.f);
	FAeroResult Aero;
	float Rho = RhoSeaLevel;

	for (int32 i = 0; i < Steps; ++i)
	{
		const float AltitudeM = FlightModelOrigin::AbsoluteHeightM(State.Location, State.WorldOrigin) + Params.WorldOriginAltitudeM;
		Rho = AirDensity(AltitudeM);

		Drogue += (DrogueTarget - Drogue) * DrogueBlend;

		Aero = ComputeAero(Params, Cal, Inputs, Rot, VelMs - WindMs, Omega, Drogue, Rho);

		const FVector AccelWorld = Rot.RotateVector(Aero.Force) / Cal.Mass + FVector(0.f, 0.f, -Gravity);
		VelMs += AccelWorld * H;
		State.Location += VelMs * H * MToCm;

		const FVector IOmega = Omega * Inertia;
		const FVector OmegaDot = (Aero.Torque - FVector::CrossProduct(Omega, IOmega)) / Inertia;
		Omega += OmegaDot * H;

		const float AngSpeed = Omega.Size();
		if (AngSpeed > KINDA_SMALL_NUMBER)
		{
			Rot = Rot * FQuat(Omega / AngSpeed, AngSpeed * H);
			Rot.Normalize();
		}
	}

	State.Velocity = VelMs * MToCm;
	State.AngularVelocity = Omega;
	State.Rotation = Rot;
	State.DrogueOpen = Drogue;

	// --- Telemetry (per simulated second) ---
	const float Sink = -VelMs.Z;
	Telemetry.TrueAirspeedKmh = Aero.Airspeed * 3.6f;
	Telemetry.IndicatedAirspeedKmh = Aero.Airspeed * FMath::Sqrt(Rho / RhoSeaLevel) * 3.6f;
	Telemetry.VarioMs = VelMs.Z;
	Telemetry.GlideRatio = Sink > 0.05f ? FVector2D(VelMs.X, VelMs.Y).Size() / Sink : 0.f;
	Telemetry.AltitudeM = FlightModelOrigin::AbsoluteHeightM(State.Location, State.WorldOrigin) + Params.WorldOriginAltitudeM;
	Telemetry.AngleOfAttackDeg = FMath::RadiansToDegrees(Aero.Alpha);
	Telemetry.SideslipDeg = FMath::RadiansToDegrees(Aero.Beta);
	Telemetry.GLoad = Aero.LoadFactor;
	Telemetry.StallAmount = Aero.Stall;
	Telemetry.WeightShiftAuthority = Aero.WeightShift;
	Telemetry.DrogueOpen = Drogue;
	Telemetry.DrogueDragN = Aero.DrogueDrag;
	Telemetry.Rotation = Rot.Rotator();
}

FHangGliderState UHangGliderFlightModel::MakeHangGliderState(const FHangGliderParams& Params, FVector Location, FRotator Rotation)
{
	FHangGliderState S;
	S.Location = Location;
	S.Rotation = Rotation.Quaternion();
	S.Velocity = S.Rotation.GetForwardVector() * (Params.TrimSpeedKmh / 3.6f) * HangGliderFM::MToCm;
	S.AngularVelocity = FVector::ZeroVector;
	S.DrogueOpen = 0.f;
	return S;
}

FTransform UHangGliderFlightModel::GetHangGliderTransform(const FHangGliderState& State)
{
	return FTransform(State.Rotation, State.Location);
}