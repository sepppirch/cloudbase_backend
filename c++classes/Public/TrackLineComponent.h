// Animated GPS track drawn as a 1-pixel line (constant width at any distance, like debug lines).
//
// The points are uploaded to the render thread once. Animating only sends the current time
// (and new points while recording), so the per-frame game-thread cost does not grow with the track length.
// Works in Shipping builds.
//
// Usage:
//   Track->SetTrack(WorldPoints, Times);   // once, when the track is loaded (Times in seconds, ascending)
//   Track->SetCurrentTime(SimTime);        // every tick: draws everything with Time <= SimTime
// or, while recording:
//   Track->AddPoint(WorldPos, SimTime);    // appends one point, no full rebuild

#pragma once

#include "CoreMinimal.h"
#include "Components/PrimitiveComponent.h"
#include "TrackLineComponent.generated.h"

UCLASS(ClassGroup = (Rendering), meta = (BlueprintSpawnableComponent))
class COLAB_API UTrackLineComponent : public UPrimitiveComponent
{
	GENERATED_BODY()

public:
	UTrackLineComponent();

	/** Line color. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Track")
	FLinearColor LineColor = FLinearColor(1.f, 0.2f, 0.f);

	/** Draw on top of the scene instead of being hidden by terrain. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Track")
	bool bForeground = false;

	/** Only the last TailSeconds before the current time are drawn. 0 = draw the whole track up to now. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Track", meta = (ClampMin = "0"))
	float TailSeconds = 0.f;

	/**
	 * Replaces the track. Points are world positions (cm) at the time of the call; they are stored relative
	 * to this component, so they move with it (e.g. on world origin rebasing).
	 * Times: one per point, whole seconds (e.g. seconds since midnight), ascending. Empty = no animation, the whole track is drawn.
	 */
	UFUNCTION(BlueprintCallable, Category = "Track")
	void SetTrack(const TArray<FVector>& WorldPoints, const TArray<int32>& Times);

	/** Appends one point (world position, cm). Time must not be earlier than the last point's. */
	UFUNCTION(BlueprintCallable, Category = "Track")
	void AddPoint(const FVector& WorldPoint, int32 Time);

	/** Draws the track up to this time (seconds). A fraction is allowed: the last segment is interpolated, so the line grows smoothly between whole-second points. */
	UFUNCTION(BlueprintCallable, Category = "Track")
	void SetCurrentTime(float Time);

	UFUNCTION(BlueprintCallable, Category = "Track")
	void ClearTrack();

	UFUNCTION(BlueprintCallable, Category = "Track")
	void SetLineColor(const FLinearColor& Color);

	UFUNCTION(BlueprintCallable, Category = "Track")
	void SetTailSeconds(float Seconds);

	UFUNCTION(BlueprintPure, Category = "Track")
	int32 GetNumPoints() const { return LocalPoints.Num(); }

	//~ UPrimitiveComponent
	virtual FPrimitiveSceneProxy* CreateSceneProxy() override;
	virtual FBoxSphereBounds CalcBounds(const FTransform& LocalToWorld) const override;

private:
	friend class FTrackLineSceneProxy;

	TArray<FVector> LocalPoints; // relative to the component
	TArray<int32> Times;         // empty = not animated
	float CurrentTime = 0.f;
	FBox LocalBox = FBox(ForceInit); // grows with a margin, so adding points rarely changes the bounds
};
