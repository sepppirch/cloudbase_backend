#include "WingsuitFlightModel.h"
#include "FlightModelOrigin.h"
#include "FlightModelTurbulence.h"
#include "FlightModelJson.h"

namespace WingsuitFM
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

	/** Polar derived from best glide ratio + speed (parabolic polar: L/D max at CL* = sqrt(CD0/K)). */
	struct FPolar
	{
		float CLStar = 0.f, CD0 = 0.f, K = 0.f, LiftSlope = 0.f, TrimAlpha = 0.f;
		float PitchControl = 0.f, RollControl = 0.f;
	};

	FPolar MakePolar(const FWingsuitParams& P)
	{
		FPolar C;
		const float Area = FMath::Max(P.WingAreaM2, 0.1f);
		const float Span = FMath::Max(P.WingSpanM, 0.1f);
		const float Weight = FMath::Max(P.MassKg, 1.f) * Gravity;
		const float E = FMath::Max(P.BestGlideRatio, 0.5f);
		const float V = FMath::Max(P.BestGlideSpeedKmh / 3.6f, 5.f);
		const float Gamma = FMath::Atan(1.f / E);

		C.CLStar = 2.f * Weight * FMath::Cos(Gamma) / (RhoSeaLevel * V * V * Area);
		C.CD0 = C.CLStar / (2.f * E);
		C.K = 1.f / (2.f * E * C.CLStar);

		const float AspectRatio = Span * Span / Area;
		C.LiftSlope = PI * AspectRatio * 0.5f;          // slender-wing theory, low aspect ratio
		C.TrimAlpha = C.CLStar / C.LiftSlope;           // neutral pitch input flies best glide

		C.PitchControl = FMath::Abs(P.PitchStability) * FMath::Sin(Rad(P.PitchRangeDeg));
		C.RollControl = FMath::Abs(P.RollDamping) * Rad(P.MaxRollRateDegS) * Span / (2.f * V);
		return C;
	}

	struct FAeroResult
	{
		FVector Force = FVector::ZeroVector;  // N, body
		FVector Torque = FVector::ZeroVector; // N*m, body, UE quaternion convention
		float Airspeed = 0.f, Alpha = 0.f, Beta = 0.f, Stall = 0.f;
	};

	/*
	 * Body: X = head direction, Y = right hand, Z = back (up in normal flight).
	 * Positive angular velocity about X = roll LEFT, Y = pitch DOWN, Z = yaw RIGHT (UE quaternion math).
	 * Coefficients use pilot signs (roll right, nose up, nose right = positive).
	 */
	FAeroResult ComputeAero(const FWingsuitParams& P, const FPolar& C, const FWingsuitInputs& In,
		const FQuat& Rot, const FVector& AirVelWorldMs, const FVector& Omega, float Inflation, float Rho)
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

		// --- Pressurized suit: calibrated polar with smooth stall ---
		const float StallAlpha = Rad(P.StallAlphaDeg);
		const float Width = Rad(FMath::Max(P.StallSharpnessDeg, 0.1f));
		const float Stall = FMath::Max(Sigmoid((Alpha - StallAlpha) / Width), Sigmoid((-StallAlpha - Alpha) / Width));
		R.Stall = Stall;

		const float SinPost = FMath::Sin(AlphaPost);
		const float CLFlight = FMath::Lerp(C.LiftSlope * Alpha, P.PostStallCL * FMath::Sin(2.f * AlphaPost), Stall);
		const float CDFlight = C.CD0 + C.K * CLFlight * CLFlight + Stall * P.PostStallCD * SinPost * SinPost;

		// --- Deflated suit: falling body ---
		const float Area = FMath::Max(P.WingAreaM2, 0.1f);
		const float SinA = FMath::Sin(Alpha);
		const float CLBody = P.BodyCL * FMath::Sin(2.f * AlphaPost);
		const float CDBody = (P.DragAreaHeadDownM2 + (P.DragAreaFlatM2 - P.DragAreaHeadDownM2) * SinA * SinA) / Area;

		const float CL = FMath::Lerp(CLBody, CLFlight, Inflation);
		const float CD = FMath::Lerp(CDBody, CDFlight, Inflation);
		const float CY = P.SideForce * Beta;

		const float QS = 0.5f * Rho * V * V * Area;
		const FVector LiftDir = FVector::CrossProduct(U, FVector::RightVector); // shrinks with sideslip
		R.Force = (LiftDir * CL - U * CD + FVector(0.f, CY, 0.f)) * QS;

		// --- Moments ---
		const float Vr = FMath::Max(V, 5.f);
		const float Span = P.WingSpanM;
		const float Chord = P.ReferenceChordM;
		const float RollRate = -Omega.X;  // + = right hand down
		const float PitchRate = -Omega.Y; // + = head up
		const float YawRate = Omega.Z;    // + = head right

		const float Roll = FMath::Clamp(In.Roll, -1.f, 1.f);
		const float Pitch = FMath::Clamp(In.Pitch, -1.f, 1.f);

		// Control authority only exists with a pressurized suit
		const float Cl = P.DihedralEffect * Beta
			+ P.RollDamping * RollRate * Span / (2.f * Vr)
			+ Inflation * C.RollControl * Roll;
		// Body weathervanes towards trim AoA from any attitude (sin keeps it well-behaved when tumbling)
		const float Cm = P.PitchStability * FMath::Sin(Alpha - C.TrimAlpha)
			+ P.PitchDamping * PitchRate * Chord / (2.f * Vr)
			+ Inflation * C.PitchControl * Pitch;
		const float Cn = P.YawStability * Beta + P.YawDamping * YawRate * Span / (2.f * Vr);

		R.Torque = FVector(-Cl * QS * Span, -Cm * QS * Chord, Cn * QS * Span);
		return R;
	}
}

void UWingsuitFlightModel::StepWingsuit(const UObject* WorldContextObject, const FWingsuitParams& Params, const FWingsuitInputs& Inputs,
	FWingsuitState& State, float DeltaTime, float TimeMultiplier, FVector WindVelocity, float Turbulence,
	FWingsuitTelemetry& Telemetry)
{
	// Follow world origin rebasing before anything uses State.Location
	FlightModelOrigin::Track(WorldContextObject, State.Location, State.WorldOrigin, State.bWorldOriginSet);

	using namespace WingsuitFM;

	const float SimDeltaTime = FMath::Clamp(DeltaTime, 0.f, MaxRealDeltaTime)
		* FMath::Clamp(TimeMultiplier, 0.f, MaxTimeMultiplier);
	if (SimDeltaTime <= 0.f || Params.MassKg <= 0.f)
	{
		return; // paused or invalid
	}

	const FPolar Polar = MakePolar(Params);
	const int32 Steps = FMath::Max(1, FMath::CeilToInt(SimDeltaTime / MaxSubstep));
	const float H = SimDeltaTime / Steps;

	const FVector WindMs = WindVelocity * CmToM;
	const FVector Inertia(
		FMath::Max(Params.Inertia.X, 0.5f),
		FMath::Max(Params.Inertia.Y, 0.5f),
		FMath::Max(Params.Inertia.Z, 0.5f));
	const float InflStart = Params.InflationStartSpeedKmh / 3.6f;
	const float InflFull = FMath::Max(Params.FullFlightSpeedKmh / 3.6f, InflStart + 1.f);
	const float InflBlend = Params.InflationTime > KINDA_SMALL_NUMBER
		? 1.f - FMath::Exp(-H / Params.InflationTime) : 1.f;

	FVector VelMs = State.Velocity * CmToM;
	FVector Omega = State.AngularVelocity;
	FVector Gust = State.GustVelocity;
	FVector GustRates = State.GustRates;
	FQuat Rot = State.Rotation.GetNormalized();
	float Inflation = FMath::Clamp(State.Inflation, 0.f, 1.f);
	FAeroResult Aero;
	float Rho = RhoSeaLevel;

	for (int32 i = 0; i < Steps; ++i)
	{
		const float AltitudeM = FlightModelOrigin::AbsoluteHeightM(State.Location, State.WorldOrigin) + Params.WorldOriginAltitudeM;
		Rho = AirDensity(AltitudeM);
		FlightModelTurbulence::Step(Turbulence, (VelMs - WindMs - Gust).Size(), H, Params.WingSpanM, Gust, GustRates);
		const FVector AirVel = VelMs - WindMs - Gust;

		// Suit pressurizes with indicated airspeed (ram air), with a fill delay
		const float Ias = AirVel.Size() * FMath::Sqrt(Rho / RhoSeaLevel);
		const float Target = FMath::SmoothStep(InflStart, InflFull, Ias);
		Inflation += (Target - Inflation) * InflBlend;

		Aero = ComputeAero(Params, Polar, Inputs, Rot, AirVel, Omega - GustRates, Inflation, Rho);

		const FVector AccelWorld = Rot.RotateVector(Aero.Force) / Params.MassKg + FVector(0.f, 0.f, -Gravity);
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
	State.GustVelocity = Gust;
	State.GustRates = GustRates;
	State.Rotation = Rot;
	State.Inflation = Inflation;

	// --- Telemetry (per simulated second) ---
	const float Sink = -VelMs.Z;
	const float Horizontal = FVector2D(VelMs.X, VelMs.Y).Size();
	Telemetry.TrueAirspeedKmh = Aero.Airspeed * 3.6f;
	Telemetry.GustMs = Gust.Size();
	Telemetry.IndicatedAirspeedKmh = Aero.Airspeed * FMath::Sqrt(Rho / RhoSeaLevel) * 3.6f;
	Telemetry.HorizontalSpeedKmh = Horizontal * 3.6f;
	Telemetry.VarioMs = VelMs.Z;
	Telemetry.GlideRatio = Sink > 0.05f ? Horizontal / Sink : 0.f;
	Telemetry.AltitudeM = FlightModelOrigin::AbsoluteHeightM(State.Location, State.WorldOrigin) + Params.WorldOriginAltitudeM;
	Telemetry.AngleOfAttackDeg = FMath::RadiansToDegrees(Aero.Alpha);
	Telemetry.SideslipDeg = FMath::RadiansToDegrees(Aero.Beta);
	Telemetry.GLoad = Aero.Force.Z / (Params.MassKg * Gravity);
	Telemetry.Inflation = Inflation;
	Telemetry.StallAmount = Aero.Stall;
	Telemetry.Rotation = Rot.Rotator();
}

FWingsuitState UWingsuitFlightModel::MakeWingsuitState(FVector Location, FRotator Rotation, FVector InitialVelocity)
{
	FWingsuitState S;
	S.Location = Location;
	S.Rotation = Rotation.Quaternion();
	S.Velocity = InitialVelocity;
	S.AngularVelocity = FVector::ZeroVector;
	S.Inflation = 0.f;
	return S;
}

FTransform UWingsuitFlightModel::GetWingsuitTransform(const FWingsuitState& State)
{
	return FTransform(State.Rotation, State.Location);
}

bool UWingsuitFlightModel::WingsuitParamsFromJson(const FString& JsonString, const FWingsuitParams& BaseParams,
	FWingsuitParams& OutParams, FString& OutName)
{
	TSharedPtr<FJsonObject> Json;
	if (!FlightModelJson::Parse(JsonString, Json, TEXT("WingsuitParamsFromJson")))
	{
		OutParams = BaseParams;
		OutName.Reset();
		return false;
	}
	return WingsuitParamsFromJsonObject(Json, BaseParams, OutParams, OutName);
}

bool UWingsuitFlightModel::WingsuitParamsFromJsonObject(const TSharedPtr<FJsonObject>& InJson, const FWingsuitParams& BaseParams,
	FWingsuitParams& OutParams, FString& OutName)
{
	using namespace FlightModelJson;

	OutParams = BaseParams;
	OutName.Reset();
	if (!InJson.IsValid())
	{
		return false;
	}

	const TSharedPtr<FJsonObject> Json = Section(InJson, TEXT("wingsuit"));
	Json->TryGetStringField(TEXT("Name"), OutName);
	Json->TryGetStringField(TEXT("TextureName"), OutParams.TextureName); // missing: keep BaseParams' texture

	// Ranges match the sliders in the task designer (UI/taskcreator.html); generated by aircraft_setup.py
	ReadFloat(Json, TEXT("MassKg"),                 OutParams.MassKg,                 50.0f, 130.0f);
	ReadFloat(Json, TEXT("BestGlideRatio"),         OutParams.BestGlideRatio,         1.5f, 4.0f);
	ReadFloat(Json, TEXT("BestGlideSpeedKmh"),      OutParams.BestGlideSpeedKmh,      80.0f, 250.0f);
	ReadFloat(Json, TEXT("WingAreaM2"),             OutParams.WingAreaM2,             0.8f, 2.5f);
	ReadFloat(Json, TEXT("WingSpanM"),              OutParams.WingSpanM,              1.4f, 2.4f);
	ReadFloat(Json, TEXT("MaxRollRateDegS"),        OutParams.MaxRollRateDegS,        20.0f, 200.0f);
	ReadFloat(Json, TEXT("PitchRangeDeg"),          OutParams.PitchRangeDeg,          3.0f, 20.0f);
	ReadFloat(Json, TEXT("ReferenceChordM"),        OutParams.ReferenceChordM,        0.5f, 1.5f);
	ReadVector(Json, TEXT("Inertia"), OutParams.Inertia,
		FVector(3.0f, 5.0f, 5.0f), FVector(40.0f, 60.0f, 80.0f));
	ReadFloat(Json, TEXT("InflationStartSpeedKmh"), OutParams.InflationStartSpeedKmh, 20.0f, 100.0f);
	ReadFloat(Json, TEXT("FullFlightSpeedKmh"),     OutParams.FullFlightSpeedKmh,     50.0f, 160.0f);
	ReadFloat(Json, TEXT("InflationTime"),          OutParams.InflationTime,          0.1f, 3.0f);
	ReadFloat(Json, TEXT("BodyCL"),                 OutParams.BodyCL,                 0.0f, 1.0f);
	ReadFloat(Json, TEXT("DragAreaHeadDownM2"),     OutParams.DragAreaHeadDownM2,     0.05f, 0.6f);
	ReadFloat(Json, TEXT("DragAreaFlatM2"),         OutParams.DragAreaFlatM2,         0.2f, 1.2f);
	ReadFloat(Json, TEXT("StallAlphaDeg"),          OutParams.StallAlphaDeg,          12.0f, 35.0f);
	ReadFloat(Json, TEXT("StallSharpnessDeg"),      OutParams.StallSharpnessDeg,      0.5f, 6.0f);
	ReadFloat(Json, TEXT("PostStallCL"),            OutParams.PostStallCL,            0.1f, 1.5f);
	ReadFloat(Json, TEXT("PostStallCD"),            OutParams.PostStallCD,            0.3f, 2.0f);
	ReadFloat(Json, TEXT("PitchStability"),         OutParams.PitchStability,         -3.0f, -0.1f);
	ReadFloat(Json, TEXT("PitchDamping"),           OutParams.PitchDamping,           -30.0f, -1.0f);
	ReadFloat(Json, TEXT("RollDamping"),            OutParams.RollDamping,            -1.5f, -0.05f);
	ReadFloat(Json, TEXT("DihedralEffect"),         OutParams.DihedralEffect,         -0.3f, 0.0f);
	ReadFloat(Json, TEXT("YawStability"),           OutParams.YawStability,           0.0f, 0.4f);
	ReadFloat(Json, TEXT("YawDamping"),             OutParams.YawDamping,             -0.6f, -0.01f);
	ReadFloat(Json, TEXT("SideForce"),              OutParams.SideForce,              -1.0f, 0.0f);
	ReadFloat(Json, TEXT("WorldOriginAltitudeM"),   OutParams.WorldOriginAltitudeM,   -500.0f, 5000.0f);
	return true;
}
