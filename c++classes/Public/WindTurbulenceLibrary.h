#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "WindTurbulenceLibrary.generated.h"

/**
 * Turbulence from the Niagara wind grid (the WindGrid vector array).
 *
 * Grid layout, same as the SampleWindGrid scratch module:
 *   Index = X + Y * NX + Z * NX * NY, cell centre = GridOrigin + (X + 0.5, Y + 0.5, Z + 0.5) * CellSize.
 */
UCLASS()
class COLAB_API UWindTurbulenceLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/**
	 * 0..1 turbulence at Location, for the Turbulence input of the flight models.
	 * Measures how much the wind varies around each cell (RMS deviation of the 3x3x3 neighbours from their mean),
	 * interpolated between the 8 nearest cell centres so it changes smoothly while flying.
	 * @param WindGrid           Wind vectors (cm/s), the array you send to Niagara
	 * @param GridOrigin         Corner of the grid (world, cm)
	 * @param CellSize           Cell edge (cm)
	 * @param GridDims           Cells in X, Y, Z
	 * @param Location           Where to sample (world, cm), e.g. the pawn location
	 * @param FullTurbulenceMs   Variation (m/s) that gives 1.0
	 * @param Variation          Out: the raw variation at Location (m/s)
	 */
	UFUNCTION(BlueprintPure, Category = "Wind", meta = (AdvancedDisplay = "FullTurbulenceMs"))
		static float TurbulenceFromWindGrid(const TArray<FVector>& WindGrid, FVector GridOrigin, float CellSize, FVector GridDims,
			FVector Location, float& Variation, float FullTurbulenceMs = 3.f);
};
