#include "LineDrawLibrary.h"

#include "Components/LineBatchComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "SceneManagement.h"

namespace
{
	// Same batcher choice as DrawDebugLine: lines that must outlive this frame go to the persistent batcher.
	ULineBatchComponent* PickBatcher(UWorld* World, bool bPersistent, float LifeTime, bool bForeground)
	{
		if (bPersistent || LifeTime > 0.f)
		{
			return World->PersistentLineBatcher;
		}
		return bForeground ? World->ForegroundLineBatcher : World->LineBatcher;
	}
}

void ULineDrawLibrary::DrawPolyline(const UObject* WorldContextObject, const TArray<FVector>& Points,
	const FLinearColor& Color, float Thickness, float LifeTime, bool bPersistent, bool bClosedLoop, bool bForeground)
{
	if (Points.Num() < 2 || !GEngine)
	{
		return;
	}
	UWorld* World = GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::LogAndReturnNull);
	if (!World || World->GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	ULineBatchComponent* Batcher = PickBatcher(World, bPersistent, LifeTime, bForeground);
	if (!Batcher)
	{
		return;
	}

	// -1 = until flushed; 0 = the batcher's default (one frame)
	const float LineLifeTime = bPersistent ? -1.f : (LifeTime > 0.f ? LifeTime : Batcher->DefaultLifeTime);
	const uint8 Depth = bForeground ? SDPG_Foreground : SDPG_World;
	const float Width = FMath::Max(0.f, Thickness);

	TArray<FBatchedLine> Lines;
	Lines.Reserve(Points.Num());
	for (int32 i = 1; i < Points.Num(); ++i)
	{
		Lines.Emplace(Points[i - 1], Points[i], Color, LineLifeTime, Width, Depth);
	}
	if (bClosedLoop && Points.Num() > 2)
	{
		Lines.Emplace(Points.Last(), Points[0], Color, LineLifeTime, Width, Depth);
	}
	Batcher->DrawLines(Lines); // one render-state update for the whole polyline
}

void ULineDrawLibrary::ClearPersistentLines(const UObject* WorldContextObject)
{
	UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::LogAndReturnNull) : nullptr;
	if (World && World->PersistentLineBatcher)
	{
		World->PersistentLineBatcher->Flush();
	}
}
