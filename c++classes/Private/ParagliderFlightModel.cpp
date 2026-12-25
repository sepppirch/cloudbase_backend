#include "ParagliderFlightModel.h"
#include "FlightModelOrigin.h"
#include "FlightModelTurbulence.h"
#include "Misc/Crc.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace ParagliderFM
{
	constexpr float CmToM = 0.01f;
	constexpr float MToCm = 100.f;
	constexpr float Gravity = 9.80665f;
	constexpr float RhoSeaLevel = 1.225f;
	constexpr float MaxSubstep = 1.f / 120.f;
	constexpr float MaxRealDeltaTime = 0.1f;   // hitch protection, applied before the time multiplier
	constexpr float MaxTimeMultiplier = 16.f;

	constexpr float StallFadeTime = 1.f;   // s, how fast the stall of one side fades in a spin after releasing the brakes

	// Shoot of a wing that was far behind the pilot
	constexpr float ShootAccelMax = 11.f;  // rad/s^2 at SurgeStrength 1
	constexpr float ShootTime = 1.f;       // s, how long the energy lasts
	constexpr float ShootStallCharge = 0.65f; // energy of a wing recovering from a full stall, times SurgeStrength squared
	constexpr float FrontalDuration = 2.4f; // s, full frontal collapse after an uncaught shoot
	constexpr float FrontalOpenTime = 0.3f; // s, reopening at the end of it
	constexpr float FrontalCD = 0.9f;       // drag of the collapsed wing: drags it back above/behind the pilot
	constexpr float ShootBrakeRate = 8.f;  // 1/s at full brakes
	constexpr float ShootBrakeDamping = 12.f; // 1/s at full brakes, on forward pitching faster than 0.5 rad/s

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

	// ---------------- Wing classes & derived geometry ----------------

	FParagliderClassData MakeClass(float Trim, float Accel, float Stall, float AR, float CD0, float StallSharp,
		float Collapse, float CmQ, float ClP, float CnR, float Recovery, float Surge, float BrakeCurve)
	{
		FParagliderClassData C;
		C.TrimSpeedKmh = Trim;
		C.AcceleratedSpeedKmh = Accel;
		C.StallSpeedKmh = Stall;
		C.ReferenceWingLoading = 3.4f;
		C.TypicalAspectRatio = AR;
		C.ProfileDrag = CD0;
		C.StallSharpnessDeg = StallSharp;
		C.CollapseAlphaDeg = Collapse;
		C.PitchDamping = CmQ;
		C.RollDamping = ClP;
		C.YawDamping = CnR;
		C.StallRecovery = Recovery;
		C.SurgeStrength = Surge;
		C.BrakeCurve = BrakeCurve;
		return C;
	}

	FParagliderClassData ClassPreset(EParagliderClass Class)
	{
		switch (Class)
		{
			//                                            trim  bar   stall AR    CD0     sharp collapse CmQ    ClP     CnR     recov surge  brake
		case EParagliderClass::EN_A: return MakeClass(36.f, 47.f, 21.f, 5.0f, 0.022f, 1.0f, -3.0f, -12.f, -0.25f, -0.12f, 0.9f, 0.6f, 1.5f);
		case EParagliderClass::EN_C: return MakeClass(38.f, 55.f, 22.f, 6.2f, 0.018f, 0.6f, -1.0f, -8.f, -0.15f, -0.08f, 0.9f, 0.95f, 1.9f);
		case EParagliderClass::EN_D: return MakeClass(39.f, 60.f, 23.f, 6.9f, 0.015f, 0.5f, -0.5f, -6.f, -0.12f, -0.06f, 0.9f, 1.05f, 2.1f);
		default:                     return MakeClass(37.f, 51.f, 21.f, 5.5f, 0.021f, 0.8f, -2.0f, -10.f, -0.20f, -0.10f, 0.9f, 0.7f, 1.7f);
		}
	}

	/** Fully resolved wing: SI units, radians. Floats only - it is hashed to detect changes. */
	struct FWing
	{
		float Mass, Area, AspectRatio, Oswald, LineLength, FlatSpan;
		float ArcRadius, ArcCenterHeight, Cant, RefSpan, RefChord;
		float InertiaX, InertiaY, InertiaZ;
		float LiftSlope, ZeroLiftAlpha, StallAlpha, StallWidth, PostStallCL, PostStallCD;
		float CollapseAlpha, CollapseWidth, CD0, PilotDragArea, BrakeCD, BrakeCurve, StallMargin;
		float CmQ, ClP, CnR, CnBeta, StallYawLoss, StallRecovery, SurgeStrength;
		float VTrim, VAccel, VStall;
	};

	// ---------------- JSON (in-game menu) ----------------

	/** Sets Field from Obj[Key] if present and a finite number, clamped to [Min, Max]. */
	void ReadJsonFloat(const TSharedPtr<FJsonObject>& Obj, const TCHAR* Key, float& Field, float Min, float Max)
	{
		double Value = 0.0;
		if (Obj.IsValid() && Obj->TryGetNumberField(Key, Value))
		{
			const float F = static_cast<float>(Value);
			if (FMath::IsFinite(F))
			{
				Field = FMath::Clamp(F, Min, Max);
			}
		}
	}

	/** Wing class by its short name ("EN_A" ... "EN_D", "Custom"), case-insensitive. */
	bool ParseWingClass(const FString& Name, EParagliderClass& OutClass)
	{
		const UEnum* Enum = StaticEnum<EParagliderClass>();
		for (int32 i = 0; i < Enum->NumEnums() - 1; ++i) // last entry is the hidden _MAX
		{
			if (Enum->GetNameStringByIndex(i).Equals(Name, ESearchCase::IgnoreCase))
			{
				OutClass = static_cast<EParagliderClass>(Enum->GetValueByIndex(i));
				return true;
			}
		}
		return false;
	}

	void ReadClassData(const TSharedPtr<FJsonObject>& O, FParagliderClassData& C)
	{
		ReadJsonFloat(O, TEXT("TrimSpeedKmh"),         C.TrimSpeedKmh,          15.f,  80.f);
		ReadJsonFloat(O, TEXT("AcceleratedSpeedKmh"),  C.AcceleratedSpeedKmh,   15.f,  100.f);
		ReadJsonFloat(O, TEXT("StallSpeedKmh"),        C.StallSpeedKmh,         10.f,  40.f);
		ReadJsonFloat(O, TEXT("ReferenceWingLoading"), C.ReferenceWingLoading,  0.5f,  10.f);
		ReadJsonFloat(O, TEXT("TypicalAspectRatio"),   C.TypicalAspectRatio,    2.f,   10.f);
		ReadJsonFloat(O, TEXT("ProfileDrag"),          C.ProfileDrag,           0.f,   0.1f);
		ReadJsonFloat(O, TEXT("StallSharpnessDeg"),    C.StallSharpnessDeg,     0.05f, 5.f);
		ReadJsonFloat(O, TEXT("CollapseAlphaDeg"),     C.CollapseAlphaDeg,     -15.f,  5.f);
		ReadJsonFloat(O, TEXT("PitchDamping"),         C.PitchDamping,         -50.f, -1.f);
		ReadJsonFloat(O, TEXT("RollDamping"),          C.RollDamping,          -2.f,  -0.02f);
		ReadJsonFloat(O, TEXT("YawDamping"),           C.YawDamping,           -1.f,  -0.01f);
		ReadJsonFloat(O, TEXT("StallRecovery"),        C.StallRecovery,         0.f,   1.f);
		ReadJsonFloat(O, TEXT("SurgeStrength"),        C.SurgeStrength,         0.f,   2.f);
		ReadJsonFloat(O, TEXT("BrakeCurve"),           C.BrakeCurve,            0.1f,  4.f);
	}

	// ---------------- Resolved wing ----------------

	FWing ResolveWing(const FParagliderParams& P)
	{
		const FParagliderClassData C = (P.WingClass == EParagliderClass::Custom) ? P.CustomClass : ClassPreset(P.WingClass);

		FWing W{};
		W.Mass = FMath::Max(P.PilotWeightKg + P.WingMassKg, 10.f);
		W.Area = FMath::Max(P.WingAreaM2, 5.f);
		W.AspectRatio = FMath::Clamp(P.AspectRatio > 0.f ? P.AspectRatio : C.TypicalAspectRatio, 2.f, 10.f);
		W.LineLength = FMath::Max(P.LineLengthM, 2.f);
		W.FlatSpan = FMath::Sqrt(W.AspectRatio * W.Area);

		// Canopy arc: radius ~0.64 x line length, but never wrapped further than ~75 deg per side
		W.ArcRadius = FMath::Min(FMath::Max(0.64f * W.LineLength, W.FlatSpan / 2.6f), 0.9f * W.LineLength);
		const float TipAngle = W.FlatSpan / (2.f * W.ArcRadius);
		W.Cant = 0.5f * TipAngle;
		W.ArcCenterHeight = W.LineLength - W.ArcRadius;
		W.RefSpan = 2.f * W.ArcRadius * FMath::Sin(TipAngle); // projected span
		W.RefChord = W.Area / W.FlatSpan;

		// Pendulum inertia scales with mass * line^2 (includes canopy apparent mass); yaw with area * span^2
		W.InertiaX = 0.215f * W.Mass * W.LineLength * W.LineLength;
		W.InertiaY = 0.258f * W.Mass * W.LineLength * W.LineLength;
		W.InertiaZ = 0.064f * W.Area * W.FlatSpan * W.FlatSpan;

		W.Oswald = FMath::Max(P.OswaldEfficiency, 0.1f);
		W.LiftSlope = 0.78f * 2.f * PI * W.AspectRatio / (W.AspectRatio + 2.f);
		W.ZeroLiftAlpha = Rad(P.ZeroLiftAlphaDeg);
		W.StallAlpha = Rad(P.StallAlphaDeg);
		W.StallWidth = Rad(FMath::Max(C.StallSharpnessDeg, 0.05f));
		W.PostStallCL = P.PostStallCL;
		W.PostStallCD = P.PostStallCD;
		W.CollapseAlpha = Rad(C.CollapseAlphaDeg);
		W.CollapseWidth = Rad(FMath::Max(P.CollapseWidthDeg, 0.05f));
		W.CD0 = C.ProfileDrag;
		W.PilotDragArea = P.PilotDragAreaM2;
		W.BrakeCD = P.BrakeCD;
		W.BrakeCurve = FMath::Max(P.BrakeCurve > 0.f ? P.BrakeCurve : C.BrakeCurve, 0.1f);
		W.StallMargin = Rad(P.StallMarginDeg);
		// Damping must be negative: positive values feed energy in and make the wing tumble. Very large values
		// make the 120 Hz integration unstable. These limits were checked in a simulation of this model.
		W.CmQ = FMath::Clamp(P.PitchDamping != 0.f ? P.PitchDamping : C.PitchDamping, -50.f, -1.f);
		W.ClP = FMath::Clamp(P.RollDamping != 0.f ? P.RollDamping : C.RollDamping, -2.f, -0.02f);
		W.CnR = FMath::Clamp(P.YawDamping != 0.f ? P.YawDamping : C.YawDamping, -1.f, -0.01f);
		W.CnBeta = P.YawStability;
		W.StallYawLoss = P.StallYawLoss;
		W.StallRecovery = C.StallRecovery;
		W.SurgeStrength = C.SurgeStrength;

		// Same wing flies faster when loaded more: V ~ sqrt(W/S)
		const float Scale = FMath::Sqrt((W.Mass / W.Area) / FMath::Max(C.ReferenceWingLoading, 0.5f));
		W.VTrim = C.TrimSpeedKmh * Scale / 3.6f;
		W.VAccel = FMath::Max(C.AcceleratedSpeedKmh, C.TrimSpeedKmh) * Scale / 3.6f;
		W.VStall = FMath::Min(C.StallSpeedKmh, C.TrimSpeedKmh * 0.95f) * Scale / 3.6f;
		return W;
	}

	int32 WingHash(const FWing& W)
	{
		const uint32 H = FCrc::MemCrc32(&W, sizeof(FWing));
		return static_cast<int32>(H == 0 ? 1u : H);
	}

	// ---------------- Aerodynamics ----------------

	float InducedK(const FWing& Wing)
	{
		return 1.f / (PI * Wing.Oswald * Wing.AspectRatio);
	}

	struct FCoeffs { float CL = 0.f, CD = 0.f, Stall = 0.f, Surge = 0.f, Collapse = 0.f; };

	/**
	 * Section coefficients of one half-wing. Brake = effective (curved) brake 0..1.
	 * StallHold 1 = beyond StallAlpha the wing stalls. 0 = hands up: a high AoA only means that the wing hangs
	 * behind the pilot, so it stays open, keeps max lift (which then points forward) and surges.
	 * CollapseShift lowers the collapse angle (rad) while the wing shoots forward: it stays open until PitchedOver.
	 * PitchedOver 0..1 = full frontal collapse after shooting to the horizon: no lift, only drag.
	 */
	FCoeffs WingCoeffs(const FWing& Wing, float Alpha, float Brake, float CamberCL, float StallHold = 1.f, float PitchedOver = 0.f,
		float CollapseShift = 0.f)
	{
		FCoeffs C;
		const float Beyond = Sigmoid((Alpha - Wing.StallAlpha) / Wing.StallWidth);
		C.Surge = Beyond * (1.f - StallHold);
		const float Excess = FMath::Clamp(Alpha - Wing.StallAlpha, 0.f, HALF_PI);
		const float Attached = Wing.LiftSlope * (FMath::Min(Alpha, Wing.StallAlpha) - Wing.ZeroLiftAlpha) * FMath::Cos(Excess);
		const float Unstalled = Wing.LiftSlope * (Alpha - Wing.ZeroLiftAlpha);
		const float Linear = FMath::Lerp(Unstalled, Attached, C.Surge) + Brake * CamberCL;
		// Flow from behind -> canopy deflated, behaves like a parachute
		const float AlphaPost = FMath::Clamp(Alpha, -HALF_PI, HALF_PI);
		const float PostCL = Wing.PostStallCL * FMath::Sin(2.f * AlphaPost);

		C.Stall = Beyond * StallHold;
		C.Collapse = FMath::Max(Sigmoid((Wing.CollapseAlpha - CollapseShift - Alpha) / Wing.CollapseWidth), PitchedOver);
		C.CL = FMath::Lerp(Linear, PostCL, C.Stall) * (1.f - 0.9f * C.Collapse);

		const float SinA = FMath::Sin(AlphaPost);
		C.CD = Wing.CD0
			+ InducedK(Wing) * C.CL * C.CL
			+ Wing.BrakeCD * Brake
			+ C.Stall * Wing.PostStallCD * SinA * SinA
			+ 0.15f * C.Collapse;
		C.CL *= 1.f - PitchedOver;
		C.CD = FMath::Lerp(C.CD, FrontalCD, PitchedOver);
		C.Stall *= 1.f - PitchedOver;
		return C;
	}

	struct FPanel { FVector Pos, X, Y, Z; };

	/** Index 0 = left half-wing, 1 = right. Body: X fwd, Y right, Z up (pilot -> wing). */
	void GetPanels(const FWing& Wing, FPanel Out[2])
	{
		for (int32 i = 0; i < 2; ++i)
		{
			const float Side = (i == 0) ? -1.f : 1.f;
			FPanel& Pn = Out[i];
			Pn.Pos = FVector(0.f, Side * Wing.ArcRadius * FMath::Sin(Wing.Cant),
				Wing.ArcCenterHeight + Wing.ArcRadius * FMath::Cos(Wing.Cant));
			Pn.X = FVector::ForwardVector;
			Pn.Z = FVector(0.f, Side * FMath::Sin(Wing.Cant), FMath::Cos(Wing.Cant)); // tilted outward, like the arc
			Pn.Y = FVector::CrossProduct(Pn.Z, Pn.X);
		}
	}

	struct FControl
	{
		float Incidence[2] = { 0.f, 0.f };
		float Brake[2] = { 0.f, 0.f };
		float CamberCL = 0.f;
		float StallHold[2] = { 1.f, 1.f };
		float PitchedOver = 0.f;
		float CollapseShift = 0.f;
		float ShootAccel = 0.f; // rad/s^2, wing forward
	};

	struct FAeroResult
	{
		FVector Force = FVector::ZeroVector;  // N, body
		FVector Torque = FVector::ZeroVector; // N*m, body, UE quaternion convention
		FCoeffs Panel[2];
		float Alpha[2] = { 0.f, 0.f };
		float Airspeed = 0.f;
	};

	FAeroResult ComputeAero(const FWing& Wing, const FControl& Ctl, float Rho,
		const FVector& AirVelBody, const FVector& Omega)
	{
		FAeroResult R;
		R.Airspeed = AirVelBody.Size();

		FPanel Panels[2];
		GetPanels(Wing, Panels);
		const float HalfArea = 0.5f * Wing.Area;
		float StallSum = 0.f;

		for (int32 i = 0; i < 2; ++i)
		{
			const FPanel& Pn = Panels[i];
			const FVector V = AirVelBody + FVector::CrossProduct(Omega, Pn.Pos); // local flow incl. rotation
			const float Speed = V.Size();
			if (Speed < 0.5f)
			{
				continue;
			}

			const float U = FVector::DotProduct(V, Pn.X);
			const float W = FVector::DotProduct(V, Pn.Z);
			float Alpha = FMath::Atan2(-W, U) + Ctl.Incidence[i];
			// Atan2 wraps at 180 deg: when the wing falls back past the vertical (flow from behind and above),
			// the AoA would jump to a large negative value and count as a frontal collapse. That is really a
			// deep stall: keep counting past 180 deg, so the wing stays stalled and shoots forward on brake release.
			// A frontal collapse needs flow onto the top surface from the front, i.e. -90 deg < AoA < CollapseAlpha.
			if (Alpha < -HALF_PI)
			{
				Alpha += 2.f * PI;
			}
			const FCoeffs C = WingCoeffs(Wing, Alpha, Ctl.Brake[i], Ctl.CamberCL, Ctl.StallHold[i], Ctl.PitchedOver, Ctl.CollapseShift);

			const float QA = 0.5f * Rho * Speed * Speed * HalfArea;
			const FVector FlowInPlane = (Pn.X * U + Pn.Z * W).GetSafeNormal();
			const FVector LiftDir = FVector::CrossProduct(FlowInPlane, Pn.Y);
			const FVector F = LiftDir * (C.CL * QA) - (V / Speed) * (C.CD * QA);

			R.Force += F;
			R.Torque += FVector::CrossProduct(Pn.Pos, F);
			// Stalled wing shoots forward once the brake is released (+Y torque = wing forward)
			R.Torque.Y += C.Stall * (1.f - Ctl.Brake[i]) * Wing.StallRecovery * QA * Wing.RefChord;

			StallSum += C.Stall;
			R.Panel[i] = C;
			R.Alpha[i] = Alpha;
		}

		// Pilot + harness drag at the CG
		R.Force -= AirVelBody * (0.5f * Rho * R.Airspeed * Wing.PilotDragArea);

		// Damping and weathercock, evaluated at the top of the canopy
		const FVector Top(0.f, 0.f, Wing.LineLength);
		const FVector VT = AirVelBody + FVector::CrossProduct(Omega, Top);
		const float SpeedT = FMath::Max(VT.Size(), 1.f);
		const float Beta = FMath::Atan2(VT.Y, VT.X);
		const float QS = 0.5f * Rho * SpeedT * SpeedT * Wing.Area;
		const float Span = Wing.RefSpan;
		const float Chord = Wing.RefChord;

		const float RollRate = -Omega.X;  // + = right side down
		const float PitchRate = -Omega.Y; // + = nose up
		const float YawRate = Omega.Z;    // + = nose right

		const float RollM = Wing.ClP * RollRate * Span / (2.f * SpeedT) * QS * Span;
		const float PitchM = Wing.CmQ * PitchRate * Chord / (2.f * SpeedT) * QS * Chord;
		const float YawFade = 1.f - 0.5f * StallSum * Wing.StallYawLoss;
		const float YawM = (Wing.CnBeta * FMath::Sin(Beta) + Wing.CnR * YawRate * Span / (2.f * SpeedT)) * QS * Span * YawFade;

		R.Torque += FVector(-RollM, -PitchM + Ctl.ShootAccel * Wing.InertiaY, YawM);
		return R;
	}

	/**
	 * Only the brakes can stall the wing: above ~20 % brake it stalls at StallAlpha, with hands up it doesn't.
	 * A wing that is swinging forward doesn't stall either, so braking stops a shoot instead of stalling the wing.
	 * Once stalled it stays stalled (also after releasing the brakes) until the AoA is below StallAlpha again.
	 * If only one side is stalled (spin) its stall also fades, otherwise the spin could go on forever.
	 */
	void UpdateStallHold(const FWing& Wing, const FControl& Ctl, const FVector& Omega, const float Alpha[2], float Dt, float Hold[2])
	{
		const float NotShooting = 1.f - FMath::Clamp((Omega.Y - 0.3f) / 0.4f, 0.f, 1.f);
		const float OneSided = FMath::Abs(Hold[0] - Hold[1]);
		for (int32 i = 0; i < 2; ++i)
		{
			const float T = FMath::Clamp((Ctl.Brake[i] - 0.15f) / 0.25f, 0.f, 1.f);
			const float Target = T * T * (3.f - 2.f * T) * NotShooting;
			Hold[i] = Alpha[i] > Wing.StallAlpha ? FMath::Max(Hold[i] * FMath::Exp(-Dt * OneSided / StallFadeTime), Target) : Target;
		}
	}

	/**
	 * 0..1: wing pitched forward to the horizon in front of the pilot. Not in steep spirals or wingovers,
	 * where the wing is at the horizon because of the bank and the lines are loaded.
	 */
	float PitchedOver(const FQuat& Rot)
	{
		const FVector Fwd = Rot.RotateVector(FVector(1.f, 0.f, 0.f));
		const FVector Right = Rot.RotateVector(FVector(0.f, 1.f, 0.f));
		const FVector Up = Rot.RotateVector(FVector(0.f, 0.f, 1.f));
		const float PastHorizon = Sigmoid((0.15f - Up.Z) / 0.02f); // half at ~81 deg
		const float NoseDown = FMath::Clamp((-Fwd.Z - 0.3f) / 0.3f, 0.f, 1.f);
		const float NotBanked = FMath::Clamp((0.7f - FMath::Abs(Right.Z)) / 0.2f, 0.f, 1.f);
		return PastHorizon * NoseDown * NotBanked;
	}

	/**
	 * A shoot that reaches the horizon ends in a full frontal collapse. When the wing reopens it is stalled, so
	 * it shoots again: the cascade goes on until the pilot catches a shoot with the brakes (or the class damps it).
	 * Returns how collapsed the wing is, 0..1.
	 */
	float UpdateFrontal(const FQuat& Rot, const FVector& Omega, float Dt, float& TimeLeft, float Hold[2])
	{
		if (TimeLeft <= 0.f && Omega.Y > 0.f && PitchedOver(Rot) > 0.5f)
		{
			TimeLeft = FrontalDuration;
		}
		if (TimeLeft <= 0.f)
		{
			return 0.f;
		}
		TimeLeft = FMath::Max(TimeLeft - Dt, 0.f);
		Hold[0] = Hold[1] = 1.f;
		return FMath::Min(TimeLeft / FrontalOpenTime, 1.f);
	}

	/** Braking a shoot keeps the leading edge open */
	float CollapseShift(const FControl& Ctl, const FVector& Omega)
	{
		const float Brake = FMath::Min(Ctl.Brake[0], Ctl.Brake[1]);
		return Rad(8.f + 6.f * FMath::Min(2.f * Brake, 1.f)) * FMath::Clamp((Omega.Y - 0.2f) / 0.4f, 0.f, 1.f);
	}

	/**
	 * A wing hanging behind the pilot stores energy (Charge 0..1: from 25 deg behind, full at 70 deg) and releases it
	 * as a forward shoot, the higher the class the harder. Braking bleeds it off, that is how the pilot stops the shoot.
	 * Recovering from a full stall with the brakes released charges it too, times SurgeStrength squared: A and B
	 * stay in front of the pilot by themselves, C and D collapse unless the pilot catches the shoot.
	 * Returns the forward pitch acceleration (rad/s^2).
	 */
	float UpdateShoot(const FWing& Wing, const FControl& Ctl, const FQuat& Rot, const FVector& Omega,
		const float Hold[2], float Dt, float& Charge)
	{
		const float FwdZ = Rot.RotateVector(FVector(1.f, 0.f, 0.f)).Z;
		const float UpZ = Rot.RotateVector(FVector(0.f, 0.f, 1.f)).Z;
		const float Behind = FwdZ > 0.f ? FMath::Atan2(FwdZ, UpZ) : 0.f;
		const float Brake = 0.5f * (Ctl.Brake[0] + Ctl.Brake[1]);
		const float StallHold = FMath::Max(Hold[0], Hold[1]);
		const float FullStall = FMath::Min(Hold[0], Hold[1]); // not in spins
		const float Open = (1.f - StallHold) * (1.f - Ctl.PitchedOver);

		Charge *= FMath::Exp(-Dt * (1.f / ShootTime + ShootBrakeRate * Brake + 10.f * Ctl.PitchedOver));
		Charge = FMath::Max(Charge, Open * FMath::Clamp((Behind - Rad(25.f)) / Rad(45.f), 0.f, 1.f));
		Charge = FMath::Max(Charge, FullStall * FMath::Max(1.f - 2.f * Brake, 0.f) * FMath::Square(Wing.SurgeStrength) * ShootStallCharge);
		return Charge * Open * FMath::Max(1.f - 2.f * Brake, 0.f) * Wing.SurgeStrength * ShootAccelMax
			- (1.f - StallHold) * Brake * ShootBrakeDamping * FMath::Max(Omega.Y - 0.5f, 0.f)
			- 4.f * Ctl.PitchedOver * FMath::Max(Omega.Y, 0.f); // collapsing takes the energy out, no endless tumbling
	}

	// ---------------- Calibration ----------------

	/** X = { Incidence, FlightPathAngle (+ = descending), FlowAngleToBody }. Returns force/moment imbalance. */
	FVector SteadyResidual(const FWing& Wing, float CamberCL, float Brake, float Speed, const float X[3])
	{
		const FQuat Q(FVector::RightVector, -(X[2] - X[1])); // body pitched nose-up by (alpha_body - gamma)
		const FVector VWorld(Speed * FMath::Cos(X[1]), 0.f, -Speed * FMath::Sin(X[1]));

		FControl Ctl;
		Ctl.Incidence[0] = Ctl.Incidence[1] = X[0];
		Ctl.Brake[0] = Ctl.Brake[1] = Brake;
		Ctl.CamberCL = CamberCL;

		const FAeroResult A = ComputeAero(Wing, Ctl, RhoSeaLevel, Q.UnrotateVector(VWorld), FVector::ZeroVector);
		const float Weight = Wing.Mass * Gravity;
		const FVector FWorld = Q.RotateVector(A.Force) + FVector(0.f, 0.f, -Weight);
		return FVector(FWorld.X / Weight, FWorld.Z / Weight, A.Torque.Y / (Weight * 5.f));
	}

	float Det3(const float M[3][3])
	{
		return M[0][0] * (M[1][1] * M[2][2] - M[1][2] * M[2][1])
			- M[0][1] * (M[1][0] * M[2][2] - M[1][2] * M[2][0])
			+ M[0][2] * (M[1][0] * M[2][1] - M[1][1] * M[2][0]);
	}

	/** Newton solve for the incidence that gives steady flight at Speed. */
	bool SolveSteady(const FWing& Wing, float CamberCL, float Brake, float Speed, float X[3])
	{
		constexpr float H = 1e-4f;
		for (int32 Iter = 0; Iter < 40; ++Iter)
		{
			const FVector R0 = SteadyResidual(Wing, CamberCL, Brake, Speed, X);
			if (R0.GetAbsMax() < 2e-5f)
			{
				return true;
			}

			float J[3][3];
			for (int32 j = 0; j < 3; ++j)
			{
				float Xh[3] = { X[0], X[1], X[2] };
				Xh[j] += H;
				const FVector Rh = SteadyResidual(Wing, CamberCL, Brake, Speed, Xh);
				for (int32 i = 0; i < 3; ++i)
				{
					J[i][j] = (Rh[i] - R0[i]) / H;
				}
			}

			const float Det = Det3(J);
			if (FMath::Abs(Det) < 1e-12f)
			{
				break;
			}

			float Dx[3];
			for (int32 j = 0; j < 3; ++j)
			{
				float M[3][3];
				FMemory::Memcpy(M, J, sizeof(M));
				for (int32 i = 0; i < 3; ++i)
				{
					M[i][j] = -R0[i];
				}
				Dx[j] = FMath::Clamp(Det3(M) / Det, -0.1f, 0.1f);
			}
			for (int32 j = 0; j < 3; ++j)
			{
				X[j] += Dx[j];
			}
		}
		return SteadyResidual(Wing, CamberCL, Brake, Speed, X).GetAbsMax() < 1e-3f;
	}

	FParagliderCalibration Calibrate(const FWing& Wing)
	{
		FParagliderCalibration Cal;
		const float Weight = Wing.Mass * Gravity;
		const float S = Wing.Area;
		const float CosPhi = FMath::Cos(Wing.Cant);
		const float K = InducedK(Wing);

		// Simple glide-polar estimate, used as the Newton starting point
		auto Analytic = [&](float V, float Brake, float& OutCL, float& OutGamma, float& OutAlphaBody)
		{
			const float Q = 0.5f * RhoSeaLevel * V * V;
			float Gamma = 0.f, CL = 0.f, CDw = 0.f;
			for (int32 i = 0; i < 12; ++i)
			{
				CL = Weight * FMath::Cos(Gamma) / (Q * S * CosPhi);
				CDw = Wing.CD0 + K * CL * CL + Wing.BrakeCD * Brake;
				Gamma = FMath::Atan((CDw + Wing.PilotDragArea / S) / (CL * CosPhi));
			}
			OutCL = CL;
			OutGamma = Gamma;
			OutAlphaBody = FMath::Atan(CDw / (CL * CosPhi));
		};

		auto Guess = [&](float V, float Brake, float CamberCL, float X[3])
		{
			float CL, Gamma, AlphaBody;
			Analytic(V, Brake, CL, Gamma, AlphaBody);
			const float AlphaWing = Wing.ZeroLiftAlpha + (CL - Brake * CamberCL) / Wing.LiftSlope;
			X[0] = AlphaWing - FMath::Atan(FMath::Tan(AlphaBody) * CosPhi);
			X[1] = Gamma;
			X[2] = AlphaBody;
		};

		bool bOk = true;
		float X[3];

		Guess(Wing.VTrim, 0.f, 0.f, X);
		bOk &= SolveSteady(Wing, 0.f, 0.f, Wing.VTrim, X);
		Cal.TrimIncidenceRad = X[0];

		Guess(Wing.VAccel, 0.f, 0.f, X);
		bOk &= SolveSteady(Wing, 0.f, 0.f, Wing.VAccel, X);
		Cal.AcceleratedIncidenceRad = X[0];

		// Brake camber: peak CL with full brakes must carry the glider at stall speed
		float CLStall, Gamma, AlphaBody;
		Analytic(Wing.VStall, 1.f, CLStall, Gamma, AlphaBody);
		float Camber = CLStall - Wing.LiftSlope * (Wing.StallAlpha - Wing.ZeroLiftAlpha);
		for (int32 It = 0; It < 6; ++It)
		{
			float Best = -BIG_NUMBER;
			for (int32 k = 0; k <= 160; ++k)
			{
				const float A = Wing.StallAlpha - 8.f * Wing.StallWidth + k * 0.1f * Wing.StallWidth;
				Best = FMath::Max(Best, WingCoeffs(Wing, A, 1.f, Camber).CL);
			}
			Camber += CLStall - Best;
		}
		Cal.BrakeCamberCL = Camber;

		// Brake incidence: full brakes put the wing just past max lift -> stall
		const float VNearStall = Wing.VStall * 1.03f;
		Guess(VNearStall, 1.f, Camber, X);
		bOk &= SolveSteady(Wing, Camber, 1.f, VNearStall, X);
		Cal.BrakeIncidenceRad = X[0] - Cal.TrimIncidenceRad + Wing.StallMargin;

		Cal.bValid = bOk;
		Cal.SourceHash = WingHash(Wing);
		return Cal;
	}

	FControl MakeControl(const FWing& Wing, const FParagliderCalibration& Cal, const FParagliderInputs& In)
	{
		FControl Ctl;
		const float Base = FMath::Lerp(Cal.TrimIncidenceRad, Cal.AcceleratedIncidenceRad, FMath::Clamp(In.SpeedBar, 0.f, 1.f));
		const float Raw[2] = { In.BrakeLeft, In.BrakeRight };
		for (int32 i = 0; i < 2; ++i)
		{
			const float Effective = FMath::Pow(FMath::Clamp(Raw[i], 0.f, 1.f), Wing.BrakeCurve);
			Ctl.Brake[i] = Effective;
			Ctl.Incidence[i] = Base + Cal.BrakeIncidenceRad * Effective;
		}
		Ctl.CamberCL = Cal.BrakeCamberCL;
		return Ctl;
	}
}

void UParagliderFlightModel::StepParaglider(const UObject* WorldContextObject, const FParagliderParams& Params, const FParagliderInputs& Inputs,
	FParagliderState& State, float DeltaTime, float TimeMultiplier, FVector WindVelocity, float Turbulence,
	FParagliderTelemetry& Telemetry)
{
	// Follow world origin rebasing before anything uses State.Location
	FlightModelOrigin::Track(WorldContextObject, State.Location, State.WorldOrigin, State.bWorldOriginSet);

	using namespace ParagliderFM;

	// Clamp the real frame time (hitches) first, then accelerate.
	// Velocities (incl. wind) are NOT scaled - only more simulated time passes per frame.
	const float SimDeltaTime = FMath::Clamp(DeltaTime, 0.f, MaxRealDeltaTime)
		* FMath::Clamp(TimeMultiplier, 0.f, MaxTimeMultiplier);
	if (SimDeltaTime <= 0.f)
	{
		return; // paused
	}

	const FWing Wing = ResolveWing(Params);
	if (State.Calibration.SourceHash != WingHash(Wing))
	{
		State.Calibration = Calibrate(Wing);
		if (!State.Calibration.bValid)
		{
			UE_LOG(LogTemp, Warning, TEXT("Paraglider calibration did not converge - check class speeds vs. wing loading."));
		}
	}

	// Hands and feet don't move instantly (in simulated time, so behaviour is identical at any multiplier)
	const float Blend = Params.ControlResponseTime > KINDA_SMALL_NUMBER
		? 1.f - FMath::Exp(-SimDeltaTime / Params.ControlResponseTime) : 1.f;
	FParagliderInputs& Sm = State.SmoothedInputs;
	Sm.BrakeLeft = FMath::Lerp(Sm.BrakeLeft, FMath::Clamp(Inputs.BrakeLeft, 0.f, 1.f), Blend);
	Sm.BrakeRight = FMath::Lerp(Sm.BrakeRight, FMath::Clamp(Inputs.BrakeRight, 0.f, 1.f), Blend);
	Sm.SpeedBar = FMath::Lerp(Sm.SpeedBar, FMath::Clamp(Inputs.SpeedBar, 0.f, 1.f), Blend);

	FControl Ctl = MakeControl(Wing, State.Calibration, Sm);
	float StallHold[2] = { State.StallHoldLeft, State.StallHoldRight };
	float ShootCharge = State.ShootCharge;
	float FrontalTime = State.FrontalTime;

	// Fixed ~120 Hz physics regardless of frame rate and time multiplier
	const int32 Steps = FMath::Max(1, FMath::CeilToInt(SimDeltaTime / MaxSubstep));
	const float H = SimDeltaTime / Steps;
	const FVector WindMs = WindVelocity * CmToM;
	const FVector Inertia(Wing.InertiaX, Wing.InertiaY, Wing.InertiaZ);

	FVector VelMs = State.Velocity * CmToM;
	FVector Omega = State.AngularVelocity;
	FVector Gust = State.GustVelocity;
	FVector GustRates = State.GustRates;
	FQuat Rot = State.Rotation.GetNormalized();
	FAeroResult Aero;

	for (int32 i = 0; i < Steps; ++i)
	{
		const float AltitudeM = FlightModelOrigin::AbsoluteHeightM(State.Location, State.WorldOrigin) + Params.WorldOriginAltitudeM;
		FlightModelTurbulence::Step(Turbulence, (VelMs - WindMs - Gust).Size(), H, Wing.FlatSpan, Gust, GustRates);
		const FVector AirVelBody = Rot.UnrotateVector(VelMs - WindMs - Gust);
		Ctl.PitchedOver = UpdateFrontal(Rot, Omega - GustRates, H, FrontalTime, StallHold);
		Ctl.StallHold[0] = StallHold[0];
		Ctl.StallHold[1] = StallHold[1];
		Ctl.CollapseShift = CollapseShift(Ctl, Omega - GustRates);
		Ctl.ShootAccel = UpdateShoot(Wing, Ctl, Rot, Omega - GustRates, StallHold, H, ShootCharge);
		Aero = ComputeAero(Wing, Ctl, AirDensity(AltitudeM), AirVelBody, Omega - GustRates);
		UpdateStallHold(Wing, Ctl, Omega - GustRates, Aero.Alpha, H, StallHold);

		const FVector AccelWorld = Rot.RotateVector(Aero.Force) / Wing.Mass + FVector(0.f, 0.f, -Gravity);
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
	State.StallHoldLeft = StallHold[0];
	State.StallHoldRight = StallHold[1];
	State.ShootCharge = ShootCharge;
	State.FrontalTime = FrontalTime;
	State.Rotation = Rot;

	// --- Telemetry (per simulated second) ---
	const float AltitudeM = FlightModelOrigin::AbsoluteHeightM(State.Location, State.WorldOrigin) + Params.WorldOriginAltitudeM;
	const float Rho = AirDensity(AltitudeM);
	const float Sink = -VelMs.Z;
	Telemetry.TrueAirspeedKmh = Aero.Airspeed * 3.6f;
	Telemetry.GustMs = Gust.Size();
	Telemetry.IndicatedAirspeedKmh = Aero.Airspeed * FMath::Sqrt(Rho / RhoSeaLevel) * 3.6f;
	Telemetry.VarioMs = VelMs.Z;
	Telemetry.AltitudeM = AltitudeM;
	Telemetry.GlideRatio = Sink > 0.05f ? FVector2D(VelMs.X, VelMs.Y).Size() / Sink : 0.f;
	Telemetry.GLoad = Aero.Force.Z / (Wing.Mass * Gravity);
	Telemetry.AngleOfAttackLeftDeg = FMath::RadiansToDegrees(Aero.Alpha[0]);
	Telemetry.AngleOfAttackRightDeg = FMath::RadiansToDegrees(Aero.Alpha[1]);
	Telemetry.StallLeft = Aero.Panel[0].Stall;
	Telemetry.StallRight = Aero.Panel[1].Stall;
	Telemetry.CollapseLeft = Aero.Panel[0].Collapse;
	Telemetry.CollapseRight = Aero.Panel[1].Collapse;
	Telemetry.Rotation = Rot.Rotator();
}

FParagliderState UParagliderFlightModel::MakeParagliderState(const FParagliderParams& Params, FVector Location, FRotator Rotation)
{
	const ParagliderFM::FWing Wing = ParagliderFM::ResolveWing(Params);
	FParagliderState S;
	S.Location = Location;
	S.Rotation = Rotation.Quaternion();
	S.Velocity = S.Rotation.GetForwardVector() * Wing.VTrim * ParagliderFM::MToCm;
	S.Calibration = ParagliderFM::Calibrate(Wing);
	return S;
}

FParagliderClassData UParagliderFlightModel::GetParagliderClassPreset(EParagliderClass WingClass)
{
	return ParagliderFM::ClassPreset(WingClass);
}

FParagliderSpecs UParagliderFlightModel::GetParagliderSpecs(const FParagliderParams& Params)
{
	const ParagliderFM::FWing W = ParagliderFM::ResolveWing(Params);
	FParagliderSpecs S;
	S.TakeoffWeightKg = W.Mass;
	S.WingLoading = W.Mass / W.Area;
	S.AspectRatio = W.AspectRatio;
	S.FlatSpanM = W.FlatSpan;
	S.ProjectedSpanM = W.RefSpan;
	S.MeanChordM = W.RefChord;
	S.TrimSpeedKmh = W.VTrim * 3.6f;
	S.AcceleratedSpeedKmh = W.VAccel * 3.6f;
	S.StallSpeedKmh = W.VStall * 3.6f;
	S.CanopyOffsetCm = FVector(0.f, 0.f, W.LineLength * ParagliderFM::MToCm);
	S.Inertia = FVector(W.InertiaX, W.InertiaY, W.InertiaZ);
	return S;
}

FTransform UParagliderFlightModel::GetParagliderTransform(const FParagliderState& State)
{
	return FTransform(State.Rotation, State.Location);
}

bool UParagliderFlightModel::ParagliderParamsFromJson(const FString& JsonString, const FParagliderParams& BaseParams,
	FParagliderParams& OutParams, FString& OutName)
{
	TSharedPtr<FJsonObject> Json;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonString);
	if (!FJsonSerializer::Deserialize(Reader, Json) || !Json.IsValid())
	{
		OutParams = BaseParams;
		OutName.Reset();
		UE_LOG(LogTemp, Warning, TEXT("ParagliderParamsFromJson: invalid JSON: %s"), *JsonString.Left(200));
		return false;
	}
	return ParagliderParamsFromJsonObject(Json, BaseParams, OutParams, OutName);
}

bool UParagliderFlightModel::ParagliderParamsFromJsonObject(const TSharedPtr<FJsonObject>& Json, const FParagliderParams& BaseParams,
	FParagliderParams& OutParams, FString& OutName)
{
	using namespace ParagliderFM;

	OutParams = BaseParams;
	OutName.Reset();
	if (!Json.IsValid())
	{
		return false;
	}

	// The main FLY button sends the whole task with the wing nested: {"paraglider": {...}, ...}
	const TSharedPtr<FJsonObject>* Nested = nullptr;
	if (Json->TryGetObjectField(TEXT("paraglider"), Nested) && Nested && Nested->IsValid())
	{
		return ParagliderParamsFromJsonObject(*Nested, BaseParams, OutParams, OutName);
	}

	Json->TryGetStringField(TEXT("Name"), OutName);
	Json->TryGetStringField(TEXT("TextureName"), OutParams.TextureName); // missing: keep BaseParams' texture

	FString ClassName;
	if (Json->TryGetStringField(TEXT("WingClass"), ClassName))
	{
		if (!ParseWingClass(ClassName, OutParams.WingClass))
		{
			UE_LOG(LogTemp, Warning, TEXT("ParagliderParamsFromJson: unknown WingClass '%s', keeping the base class"), *ClassName);
		}
	}

	// Wing
	ReadJsonFloat(Json, TEXT("PilotWeightKg"), OutParams.PilotWeightKg, 30.f, 200.f);
	ReadJsonFloat(Json, TEXT("WingMassKg"),    OutParams.WingMassKg,    1.f,  15.f);
	ReadJsonFloat(Json, TEXT("WingAreaM2"),    OutParams.WingAreaM2,    10.f, 45.f);
	ReadJsonFloat(Json, TEXT("AspectRatio"),   OutParams.AspectRatio,   0.f,  10.f);  // 0 = class value
	ReadJsonFloat(Json, TEXT("LineLengthM"),   OutParams.LineLengthM,   3.f,  12.f);

	// Handling overrides (0 = class value; the menu sends the class value while "class default" is ticked)
	ReadJsonFloat(Json, TEXT("BrakeCurve"),    OutParams.BrakeCurve,    0.f,  4.f);
	ReadJsonFloat(Json, TEXT("YawDamping"),    OutParams.YawDamping,   -1.f,  0.f);
	ReadJsonFloat(Json, TEXT("RollDamping"),   OutParams.RollDamping,  -2.f,  0.f);
	ReadJsonFloat(Json, TEXT("PitchDamping"),  OutParams.PitchDamping, -50.f, 0.f);

	// Advanced
	ReadJsonFloat(Json, TEXT("ZeroLiftAlphaDeg"),     OutParams.ZeroLiftAlphaDeg,     -10.f,   5.f);
	ReadJsonFloat(Json, TEXT("StallAlphaDeg"),        OutParams.StallAlphaDeg,          5.f,   40.f);
	ReadJsonFloat(Json, TEXT("PostStallCL"),          OutParams.PostStallCL,            0.f,   2.f);
	ReadJsonFloat(Json, TEXT("PostStallCD"),          OutParams.PostStallCD,            0.f,   3.f);
	ReadJsonFloat(Json, TEXT("CollapseWidthDeg"),     OutParams.CollapseWidthDeg,       0.05f, 5.f);
	ReadJsonFloat(Json, TEXT("OswaldEfficiency"),     OutParams.OswaldEfficiency,       0.1f,  1.f);
	ReadJsonFloat(Json, TEXT("PilotDragAreaM2"),      OutParams.PilotDragAreaM2,        0.f,   2.f);
	ReadJsonFloat(Json, TEXT("BrakeCD"),              OutParams.BrakeCD,                0.f,   1.f);
	ReadJsonFloat(Json, TEXT("StallMarginDeg"),       OutParams.StallMarginDeg,         0.f,   15.f);
	ReadJsonFloat(Json, TEXT("ControlResponseTime"),  OutParams.ControlResponseTime,    0.f,   3.f);
	ReadJsonFloat(Json, TEXT("YawStability"),         OutParams.YawStability,           0.f,   0.5f);
	ReadJsonFloat(Json, TEXT("StallYawLoss"),         OutParams.StallYawLoss,           0.f,   1.f);
	ReadJsonFloat(Json, TEXT("WorldOriginAltitudeM"), OutParams.WorldOriginAltitudeM, -1000.f, 9000.f);

	// Custom class data (the menu only sends it when WingClass is Custom)
	const TSharedPtr<FJsonObject>* CustomObj = nullptr;
	if (Json->TryGetObjectField(TEXT("CustomClass"), CustomObj) && CustomObj && CustomObj->IsValid())
	{
		ReadClassData(*CustomObj, OutParams.CustomClass);
	}

	return true;
}
