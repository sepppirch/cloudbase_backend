#pragma once

#include "CoreMinimal.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "CollisionQueryParams.h"
#include "GameFramework/Actor.h"
#include "Components/ActorComponent.h"

/**
 * Ground contact for the flight models: spring-damper contact points (wheels, skids, wingtips) with
 * rolling / sliding friction, evaluated inside the 120 Hz substeps.
 *
 * The ground is found with short vertical line traces under every contact point. Move the actor with
 * Sweep OFF: the flight model keeps the aircraft out of the ground itself.
 */
namespace FlightModelGround
{
	/** Below this speed (m/s) friction fades out linearly (smooth stand-still without jitter). */
	constexpr float SlipSpeed = 0.2f;

	/** One point that can touch the ground. Body axes (X forward, Y right, Z up), metres from the CG. */
	struct FContactPoint
	{
		FVector BodyM = FVector::ZeroVector;
		/** Spring rate, N/m. 0 disables the point. */
		float Stiffness = 0.f;
		/** Share of critical damping */
		float DampingRatio = 0.6f;
		/** Wheel: rolls along body X and grips sideways. Otherwise the point slides (skid, wingtip). */
		bool bWheel = false;
		/** Wheel: rolling friction. Skid: sliding friction. */
		float Friction = 0.5f;
		/** Wheel only: sideways grip */
		float SideFriction = 0.8f;
		/** Wheel only: extra friction at full wheel brake */
		float BrakeFriction = 0.f;
	};

	struct FQuery
	{
		const UWorld* World = nullptr;
		FCollisionQueryParams Params;
		ECollisionChannel Channel = ECC_Visibility;
	};

	/** Trace setup. The actor of WorldContextObject (or the owner of a component) is ignored. */
	inline FQuery MakeQuery(const UObject* WorldContextObject, ECollisionChannel Channel)
	{
		FQuery Q;
		Q.Channel = Channel;
		Q.Params = FCollisionQueryParams(SCENE_QUERY_STAT(FlightModelGround), false);
		if (GEngine && WorldContextObject)
		{
			Q.World = GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull);
		}
		const AActor* Self = Cast<AActor>(WorldContextObject);
		if (!Self)
		{
			if (const UActorComponent* Component = Cast<UActorComponent>(WorldContextObject))
			{
				Self = Component->GetOwner();
			}
		}
		if (Self)
		{
			Q.Params.AddIgnoredActor(Self);
		}
		return Q;
	}

	/** Vertical trace through WorldCm, from UpCm above to DownCm below. */
	inline bool Trace(const FQuery& Q, const FVector& WorldCm, float UpCm, float DownCm, FVector& OutPointCm, FVector& OutNormal)
	{
		if (!Q.World)
		{
			return false;
		}
		FHitResult Hit;
		if (!Q.World->LineTraceSingleByChannel(Hit, WorldCm + FVector(0.f, 0.f, UpCm), WorldCm - FVector(0.f, 0.f, DownCm), Q.Channel, Q.Params)
			|| Hit.bStartPenetrating)
		{
			return false;
		}
		OutPointCm = Hit.ImpactPoint;
		OutNormal = Hit.ImpactNormal.GetSafeNormal();
		if (OutNormal.IsNearlyZero())
		{
			OutNormal = FVector::UpVector;
		}
		return true;
	}

	/** Mass the body "feels like" when pushed at body point R along body direction Dir. */
	inline float EffectiveMass(const FVector& R, const FVector& Dir, float Mass, const FVector& Inertia)
	{
		const FVector RxD = FVector::CrossProduct(R, Dir);
		const float Inv = 1.f / Mass
			+ RxD.X * RxD.X / Inertia.X
			+ RxD.Y * RxD.Y / Inertia.Y
			+ RxD.Z * RxD.Z / Inertia.Z;
		return 1.f / Inv;
	}

	struct FContactResult
	{
		/** N, world frame */
		FVector ForceWorld = FVector::ZeroVector;
		/** N*m, body frame, same convention as the aero torque (Omega integration) */
		FVector TorqueBody = FVector::ZeroVector;
		/** Bit i set = point i touches the ground */
		uint32 TouchingMask = 0;
		/** Total friction force the touching points can hold without sliding (N) */
		float FrictionCapacityN = 0.f;
		/** Normal of the ground under the last touching point */
		FVector GroundNormal = FVector::UpVector;
	};

	/**
	 * Contact forces for all points at the current state.
	 * VelMs = CG velocity (m/s, world), OmegaBody = body angular velocity (rad/s), Brake 0..1, H = substep (s).
	 * Spring and damper rates are limited per point so the explicit integration stays stable at H.
	 */
	inline FContactResult Compute(const FQuery& Q, const FContactPoint* Points, int32 Num,
		const FVector& LocationCm, const FQuat& Rot, const FVector& VelMs, const FVector& OmegaBody,
		float Mass, const FVector& Inertia, float Brake, float H)
	{
		FContactResult R;
		const FVector Forward = Rot.GetForwardVector();
		const float MaxOmega = 0.5f / H;

		for (int32 i = 0; i < Num; ++i)
		{
			const FContactPoint& C = Points[i];
			if (C.Stiffness <= 0.f)
			{
				continue;
			}

			const FVector PointCm = LocationCm + Rot.RotateVector(C.BodyM) * 100.f;
			FVector GroundCm, N;
			if (!Trace(Q, PointCm, 200.f, 200.f, GroundCm, N))
			{
				continue;
			}
			const float Depth = FVector::DotProduct(GroundCm - PointCm, N) * 0.01f; // m, > 0 = below the surface
			if (Depth <= 0.f)
			{
				continue;
			}

			const FVector PointVel = VelMs + Rot.RotateVector(FVector::CrossProduct(OmegaBody, C.BodyM));
			const float Vn = FVector::DotProduct(PointVel, N);

			// --- Spring + damper along the ground normal ---
			const float MEff = EffectiveMass(C.BodyM, Rot.UnrotateVector(N), Mass, Inertia);
			const float K = FMath::Min(C.Stiffness, MEff * MaxOmega * MaxOmega);
			const float D = FMath::Min(2.f * C.DampingRatio * FMath::Sqrt(K * MEff), 0.8f * MEff / H);
			const float Fn = FMath::Max(K * Depth - D * Vn, 0.f);
			FVector F = N * Fn;

			// --- Friction in the ground plane: linear below SlipSpeed, capped at Fn * mu ---
			const FVector Vt = PointVel - N * Vn;
			auto Friction = [&](const FVector& Dir, float Limit) -> FVector
			{
				if (Limit <= 0.f)
				{
					return FVector::ZeroVector;
				}
				const float MDir = EffectiveMass(C.BodyM, Rot.UnrotateVector(Dir), Mass, Inertia);
				const float Gain = FMath::Min(Limit / SlipSpeed, 0.5f * MDir / H);
				return Dir * -FMath::Clamp(Gain * FVector::DotProduct(Vt, Dir), -Limit, Limit);
			};

			float Mu = C.Friction;
			FVector RollDir = Forward - N * FVector::DotProduct(Forward, N);
			if (C.bWheel && RollDir.Normalize())
			{
				Mu = C.Friction + C.BrakeFriction * FMath::Clamp(Brake, 0.f, 1.f);
				F += Friction(RollDir, Fn * Mu);
				F += Friction(FVector::CrossProduct(N, RollDir), Fn * C.SideFriction);
			}
			else
			{
				const float SlideSpeed = Vt.Size();
				if (SlideSpeed > KINDA_SMALL_NUMBER)
				{
					F += Friction(Vt / SlideSpeed, Fn * Mu);
				}
			}

			R.ForceWorld += F;
			R.TorqueBody += FVector::CrossProduct(C.BodyM, Rot.UnrotateVector(F));
			R.TouchingMask |= 1u << i;
			R.FrictionCapacityN += Fn * Mu;
			R.GroundNormal = N;
		}
		return R;
	}

	/**
	 * Holds the aircraft still when it is (nearly) stopped and friction can carry the forces along the ground
	 * (parked on a slope, in wind). Call after the velocity update and before the position update.
	 * ExternalForceWorld = everything except the contact forces (aero, thrust, gravity), N.
	 */
	inline void ApplyStiction(const FContactResult& Contact, const FVector& ExternalForceWorld, float H,
		FVector& VelMs, FVector& OmegaBody)
	{
		if (Contact.TouchingMask == 0 || VelMs.Size() > 0.3f || OmegaBody.Size() > 0.1f)
		{
			return;
		}
		const FVector N = Contact.GroundNormal;
		const FVector Tangential = ExternalForceWorld - N * FVector::DotProduct(ExternalForceWorld, N);
		if (Tangential.Size() >= Contact.FrictionCapacityN)
		{
			return; // engine run-up, tow start, steep slope: let it move
		}
		const float Decay = FMath::Exp(-H * 20.f);
		VelMs *= Decay;
		OmegaBody *= Decay;
		if (VelMs.Size() < 0.1f)
		{
			VelMs = N * FVector::DotProduct(VelMs, N);
		}
	}
}
