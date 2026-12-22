#pragma once

#include "CoreMinimal.h"

/**
 * Turbulence for the flight models: random gusts whose strength follows a 0..1 input
 * (e.g. the rotor score from the WindTurbulence textures).
 *
 * Gusts are first-order filtered white noise (Ornstein-Uhlenbeck), a simplified Dryden model:
 *  - a gust velocity (world, m/s) added to the wind, which changes airspeed and angle of attack;
 *  - gust rotation rates (body, rad/s): the air turning relative to the wing, which rolls/pitches/yaws it
 *    through the normal damping terms. Bigger wings average out more, so rates shrink with span.
 * The correlation time is length scale / airspeed, so faster flight meets the same eddies more often.
 * When the input drops to 0 the gusts die out smoothly instead of stopping at once.
 */
namespace FlightModelTurbulence
{
	/** RMS gust speed at Turbulence = 1 (m/s); strong rotor turbulence */
	constexpr float MaxGustMs = 4.f;
	/** Size of the eddies (m) */
	constexpr float LengthScaleM = 40.f;
	/** Vertical gusts relative to horizontal ones (rotors are mostly up/down) */
	constexpr float VerticalShare = 1.2f;
	/** Gust rotation rate at Turbulence = 1 for a 1 m span (rad/s); scales with 1/span */
	constexpr float RateAtOneMetreSpan = 3.f;

	inline float Gauss()
	{
		// Box-Muller
		const float U1 = FMath::Max(FMath::FRand(), 1e-6f);
		const float U2 = FMath::FRand();
		return FMath::Sqrt(-2.f * FMath::Loge(U1)) * FMath::Cos(2.f * PI * U2);
	}

	inline FVector Gauss3() { return FVector(Gauss(), Gauss(), Gauss()); }

	/**
	 * Advances the gusts by one physics substep.
	 * @param Turbulence  0..1 strength
	 * @param AirspeedMs  current airspeed (m/s)
	 * @param H           substep (s)
	 * @param SpanM       wing span (m)
	 * @param GustWorldMs in/out: gust velocity, world frame (m/s); add it to the wind
	 * @param GustRates   in/out: rotation rate of the air, body frame (rad/s); subtract it from Omega for the aero
	 */
	inline void Step(float Turbulence, float AirspeedMs, float H, float SpanM, FVector& GustWorldMs, FVector& GustRates)
	{
		const float T = FMath::Clamp(Turbulence, 0.f, 1.f);
		const float V = FMath::Max(AirspeedMs, 5.f);
		const float Span = FMath::Max(SpanM, 0.5f);

		// Velocity gusts, correlated over LengthScaleM of flight
		const float TauV = LengthScaleM / V;
		const float A = FMath::Exp(-H / TauV);
		const float B = FMath::Sqrt(FMath::Max(1.f - A * A, 0.f));
		const float Sigma = T * MaxGustMs;
		const FVector Noise = Gauss3() * FVector(1.f, 1.f, VerticalShare);
		GustWorldMs = GustWorldMs * A + Noise * (Sigma * B);

		// Rotation gusts change faster (eddies about the size of the wing)
		const float TauR = FMath::Max(Span, 2.f) / V;
		const float AR = FMath::Exp(-H / TauR);
		const float BR = FMath::Sqrt(FMath::Max(1.f - AR * AR, 0.f));
		const float SigmaR = T * FMath::Min(RateAtOneMetreSpan / Span, 1.f);
		GustRates = GustRates * AR + Gauss3() * (SigmaR * BR);
	}
}
