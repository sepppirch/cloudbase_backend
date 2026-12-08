#include "TrackLineComponent.h"

#include "Algo/BinarySearch.h"
#include "Engine/CollisionProfile.h"
#include "PrimitiveSceneProxy.h"
#include "RenderingThread.h"
#include "SceneManagement.h"

namespace
{
	// Grow the bounds in steps, so a recording track only rarely needs a bounds update.
	constexpr float BoundsMarginCm = 100000.f; // 1 km
}

// ---------------------------------------------------------------------------------------------
// Render-thread side: holds its own copy of the points and draws them as 1-pixel lines.

class FTrackLineSceneProxy final : public FPrimitiveSceneProxy
{
public:
	FTrackLineSceneProxy(const UTrackLineComponent* Component)
		: FPrimitiveSceneProxy(Component)
		, Points(Component->LocalPoints)
		, Times(Component->Times)
		, CurrentTime(Component->CurrentTime)
		, TailSeconds(Component->TailSeconds)
		, Color(Component->LineColor)
		, DepthPriority(Component->bForeground ? SDPG_Foreground : SDPG_World)
	{
	}

	virtual SIZE_T GetTypeHash() const override
	{
		static size_t UniquePointer;
		return reinterpret_cast<size_t>(&UniquePointer);
	}

	virtual uint32 GetMemoryFootprint() const override
	{
		return sizeof(*this) + GetAllocatedSize();
	}

	uint32 GetAllocatedSize() const
	{
		return FPrimitiveSceneProxy::GetAllocatedSize() + Points.GetAllocatedSize() + Times.GetAllocatedSize();
	}

	virtual FPrimitiveViewRelevance GetViewRelevance(const FSceneView* View) const override
	{
		FPrimitiveViewRelevance Result;
		Result.bDrawRelevance = IsShown(View);
		Result.bDynamicRelevance = true;
		Result.bShadowRelevance = false;
		Result.bEditorPrimitiveRelevance = UseEditorCompositing(View);
		return Result;
	}

	virtual void GetDynamicMeshElements(const TArray<const FSceneView*>& Views, const FSceneViewFamily& ViewFamily,
		uint32 VisibilityMap, FMeshElementCollector& Collector) const override
	{
		const int32 Num = Points.Num();
		if (Num < 2)
		{
			return;
		}

		// Visible part: [StartIndex, EndIndex] fully, plus interpolated ends.
		int32 StartIndex = 0;
		int32 EndIndex = Num - 1;
		FVector Head, Tail;
		bool bHead = false, bTail = false;
		if (Times.Num() == Num)
		{
			// first point after the current time
			const int32 After = Algo::UpperBound(Times, CurrentTime);
			if (After == 0)
			{
				return; // track has not started yet
			}
			EndIndex = After - 1;
			if (After < Num)
			{
				Head = Interpolate(After - 1, CurrentTime);
				bHead = true;
			}
			if (TailSeconds > 0.f)
			{
				const float TailTime = CurrentTime - TailSeconds;
				const int32 TailAfter = Algo::UpperBound(Times, TailTime);
				if (TailAfter >= Num)
				{
					return; // the whole track is older than the tail
				}
				StartIndex = TailAfter;
				if (TailAfter > 0)
				{
					Tail = Interpolate(TailAfter - 1, TailTime);
					bTail = true;
				}
			}
		}

		const FMatrix& ToWorld = GetLocalToWorld();
		for (int32 ViewIndex = 0; ViewIndex < Views.Num(); ++ViewIndex)
		{
			if (!(VisibilityMap & (1 << ViewIndex)))
			{
				continue;
			}
			FPrimitiveDrawInterface* PDI = Collector.GetPDI(ViewIndex);

			if (StartIndex > EndIndex)
			{
				// tail and head inside the same segment
				if (bTail && bHead)
				{
					DrawSegment(PDI, ToWorld, Tail, Head);
				}
				continue;
			}

			FVector Prev = ToWorld.TransformPosition(Points[StartIndex]);
			if (bTail)
			{
				PDI->DrawLine(ToWorld.TransformPosition(Tail), Prev, Color, DepthPriority, 0.f);
			}
			for (int32 i = StartIndex + 1; i <= EndIndex; ++i)
			{
				const FVector Next = ToWorld.TransformPosition(Points[i]);
				PDI->DrawLine(Prev, Next, Color, DepthPriority, 0.f); // thickness 0 = 1 pixel
				Prev = Next;
			}
			if (bHead)
			{
				PDI->DrawLine(Prev, ToWorld.TransformPosition(Head), Color, DepthPriority, 0.f);
			}
		}
	}

	// Called on the render thread through ENQUEUE_RENDER_COMMAND
	void SetCurrentTime_RenderThread(float Time) { CurrentTime = Time; }

	void AddPoint_RenderThread(const FVector& Point, int32 Time, bool bTimed)
	{
		Points.Add(Point);
		if (bTimed)
		{
			Times.Add(Time);
		}
	}

private:
	FVector Interpolate(int32 Index, float Time) const
	{
		const float T0 = static_cast<float>(Times[Index]), T1 = static_cast<float>(Times[Index + 1]);
		const float Alpha = T1 > T0 ? FMath::Clamp((Time - T0) / (T1 - T0), 0.f, 1.f) : 1.f;
		return FMath::Lerp(Points[Index], Points[Index + 1], Alpha);
	}

	void DrawSegment(FPrimitiveDrawInterface* PDI, const FMatrix& ToWorld, const FVector& A, const FVector& B) const
	{
		PDI->DrawLine(ToWorld.TransformPosition(A), ToWorld.TransformPosition(B), Color, DepthPriority, 0.f);
	}

	TArray<FVector> Points;
	TArray<int32> Times;
	float CurrentTime;
	float TailSeconds;
	FLinearColor Color;
	uint8 DepthPriority;
};

// ---------------------------------------------------------------------------------------------
// Game-thread side

UTrackLineComponent::UTrackLineComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
	SetGenerateOverlapEvents(false);
	CastShadow = false;
	bUseAsOccluder = false;
	SetCanEverAffectNavigation(false);
}

FPrimitiveSceneProxy* UTrackLineComponent::CreateSceneProxy()
{
	return LocalPoints.Num() >= 2 ? new FTrackLineSceneProxy(this) : nullptr;
}

FBoxSphereBounds UTrackLineComponent::CalcBounds(const FTransform& LocalToWorld) const
{
	if (!LocalBox.IsValid)
	{
		return FBoxSphereBounds(LocalToWorld.GetLocation(), FVector::ZeroVector, 0.f);
	}
	return FBoxSphereBounds(LocalBox).TransformBy(LocalToWorld);
}

void UTrackLineComponent::SetTrack(const TArray<FVector>& WorldPoints, const TArray<int32>& InTimes)
{
	const FTransform& ToWorld = GetComponentTransform();
	LocalPoints.Reset(WorldPoints.Num());
	LocalBox = FBox(ForceInit);
	for (const FVector& P : WorldPoints)
	{
		const FVector Local = ToWorld.InverseTransformPosition(P);
		LocalPoints.Add(Local);
		LocalBox += Local;
	}
	if (LocalBox.IsValid)
	{
		LocalBox = LocalBox.ExpandBy(BoundsMarginCm);
	}

	Times.Reset();
	if (InTimes.Num() == WorldPoints.Num())
	{
		Times = InTimes;
		// keep them ascending, so the binary search works with any input
		for (int32 i = 1; i < Times.Num(); ++i)
		{
			Times[i] = FMath::Max(Times[i], Times[i - 1]);
		}
	}

	UpdateBounds();
	MarkRenderStateDirty(); // new proxy with the new points (once per track)
}

void UTrackLineComponent::AddPoint(const FVector& WorldPoint, int32 Time)
{
	const FVector Local = GetComponentTransform().InverseTransformPosition(WorldPoint);
	const bool bTimed = Times.Num() == LocalPoints.Num();
	if (bTimed && Times.Num() > 0)
	{
		Time = FMath::Max(Time, Times.Last());
	}

	LocalPoints.Add(Local);
	if (bTimed)
	{
		Times.Add(Time);
	}

	const bool bOutside = !LocalBox.IsValid || !LocalBox.IsInsideOrOn(Local);
	if (bOutside)
	{
		LocalBox = (LocalBox.IsValid ? LocalBox + Local : FBox(Local, Local)).ExpandBy(BoundsMarginCm);
		UpdateBounds();
	}

	FTrackLineSceneProxy* Proxy = static_cast<FTrackLineSceneProxy*>(SceneProxy);
	if (!Proxy)
	{
		if (LocalPoints.Num() >= 2)
		{
			MarkRenderStateDirty(); // first segment: create the proxy
		}
		return;
	}
	ENQUEUE_RENDER_COMMAND(TrackLineAddPoint)(
		[Proxy, Local, Time, bTimed](FRHICommandListImmediate&)
		{
			Proxy->AddPoint_RenderThread(Local, Time, bTimed);
		});
	if (bOutside)
	{
		MarkRenderTransformDirty(); // sends the new bounds without rebuilding the proxy
	}
}

void UTrackLineComponent::SetCurrentTime(float Time)
{
	if (Time == CurrentTime)
	{
		return;
	}
	CurrentTime = Time;
	if (FTrackLineSceneProxy* Proxy = static_cast<FTrackLineSceneProxy*>(SceneProxy))
	{
		ENQUEUE_RENDER_COMMAND(TrackLineSetTime)(
			[Proxy, Time](FRHICommandListImmediate&)
			{
				Proxy->SetCurrentTime_RenderThread(Time);
			});
	}
}

void UTrackLineComponent::ClearTrack()
{
	LocalPoints.Reset();
	Times.Reset();
	LocalBox = FBox(ForceInit);
	UpdateBounds();
	MarkRenderStateDirty();
}

void UTrackLineComponent::SetLineColor(const FLinearColor& Color)
{
	LineColor = Color;
	MarkRenderStateDirty();
}

void UTrackLineComponent::SetTailSeconds(float Seconds)
{
	TailSeconds = FMath::Max(0.f, Seconds);
	MarkRenderStateDirty();
}
