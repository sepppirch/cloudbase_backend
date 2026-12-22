// Reads landscape paint layer weights at a world location, from Blueprint.
// Works in packaged builds: it uses ALandscape::RenderWeightmaps (GPU) instead of the editor-only
// GetLayerWeightAtLocation. Every call renders a tiny render target and waits for the GPU,
// so call it now and then (on a timer, on landing, ...), not every tick.
// Needs "Landscape" in PublicDependencyModuleNames in Colab.Build.cs.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "LandscapeLayerLibrary.generated.h"

class ALandscape;

UCLASS()
class COLAB_API ULandscapeLayerLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/**
	 * Weights (0..1) of the given paint layers at Location (only X/Y matter).
	 * @param LayerNames  Paint layer names as shown in the landscape paint tool (e.g. "Grass", "Rock").
	 * @param Weights     Layer name -> weight. Layers the landscape does not have come back as 0.
	 * @param Landscape   Landscape to read; leave empty to use the one under Location.
	 * @return false if there is no landscape under Location or the render failed.
	 */
	UFUNCTION(BlueprintCallable, Category = "Landscape", meta = (WorldContext = "WorldContextObject", AutoCreateRefTerm = "LayerNames"))
	static bool GetLandscapeLayerWeightsAtLocation(const UObject* WorldContextObject, FVector Location,
		const TArray<FName>& LayerNames, TMap<FName, float>& Weights, ALandscape* Landscape = nullptr);

	/** Weight (0..1) of one paint layer at Location. Returns 0 if it can't be read. */
	UFUNCTION(BlueprintCallable, Category = "Landscape", meta = (WorldContext = "WorldContextObject"))
	static float GetLandscapeLayerWeightAtLocation(const UObject* WorldContextObject, FVector Location,
		FName LayerName, ALandscape* Landscape = nullptr);

	/** The landscape whose loaded components cover Location (X/Y), or nullptr. */
	UFUNCTION(BlueprintCallable, Category = "Landscape", meta = (WorldContext = "WorldContextObject"))
	static ALandscape* FindLandscapeAtLocation(const UObject* WorldContextObject, FVector Location);
};
