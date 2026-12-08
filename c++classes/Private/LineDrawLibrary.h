// Draws lines (polylines) through an array of points using the world's line batchers.
// Unlike DrawDebugLine, this also works in Shipping builds.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "LineDrawLibrary.generated.h"

UCLASS()
class COLAB_API ULineDrawLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/**
	 * Draws connected line segments Points[0] -> Points[1] -> ... -> Points[N-1] (world space, cm).
	 * @param Thickness     Line width in cm; 0 = one pixel wide.
	 * @param LifeTime      Seconds the lines stay. 0 = one frame (call it every tick). Ignored if bPersistent.
	 * @param bPersistent   Stay until ClearPersistentLines is called.
	 * @param bClosedLoop   Also connect the last point back to the first.
	 * @param bForeground   Draw on top of the scene (not hidden by terrain).
	 */
	UFUNCTION(BlueprintCallable, Category = "Lines", meta = (WorldContext = "WorldContextObject", AutoCreateRefTerm = "Color"))
	static void DrawPolyline(const UObject* WorldContextObject, const TArray<FVector>& Points,
		const FLinearColor& Color, float Thickness = 0.f, float LifeTime = 0.f,
		bool bPersistent = false, bool bClosedLoop = false, bool bForeground = false);

	/** Removes all lines drawn with bPersistent or a LifeTime > 0. */
	UFUNCTION(BlueprintCallable, Category = "Lines", meta = (WorldContext = "WorldContextObject"))
	static void ClearPersistentLines(const UObject* WorldContextObject);
};
