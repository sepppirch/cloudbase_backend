#include "WindTurbulenceLibrary.h"

namespace
{
	/** RMS deviation (cm/s) of the wind in the 3x3x3 cells around (CX, CY, CZ) from their mean; edges use what exists */
	float CellVariation(const TArray<FVector>& Grid, int32 NX, int32 NY, int32 NZ, int32 CX, int32 CY, int32 CZ)
	{
		FVector Sum = FVector::ZeroVector;
		FVector SumSq = FVector::ZeroVector;
		int32 Count = 0;
		for (int32 Z = FMath::Max(CZ - 1, 0); Z <= FMath::Min(CZ + 1, NZ - 1); ++Z)
		{
			for (int32 Y = FMath::Max(CY - 1, 0); Y <= FMath::Min(CY + 1, NY - 1); ++Y)
			{
				for (int32 X = FMath::Max(CX - 1, 0); X <= FMath::Min(CX + 1, NX - 1); ++X)
				{
					const FVector& V = Grid[X + Y * NX + Z * NX * NY];
					Sum += V;
					SumSq += V * V;
					++Count;
				}
			}
		}
		if (Count < 2)
		{
			return 0.f;
		}
		const FVector Mean = Sum / Count;
		const FVector Var = SumSq / Count - Mean * Mean; // per axis
		return FMath::Sqrt(FMath::Max(Var.X + Var.Y + Var.Z, 0.f));
	}
}

float UWindTurbulenceLibrary::TurbulenceFromWindGrid(const TArray<FVector>& WindGrid, FVector GridOrigin, float CellSize, FVector GridDims,
	FVector Location, float& Variation, float FullTurbulenceMs)
{
	Variation = 0.f;
	const int32 NX = FMath::RoundToInt(GridDims.X);
	const int32 NY = FMath::RoundToInt(GridDims.Y);
	const int32 NZ = FMath::RoundToInt(GridDims.Z);
	if (NX < 1 || NY < 1 || NZ < 1 || CellSize <= 0.f || WindGrid.Num() < NX * NY * NZ)
	{
		return 0.f;
	}

	// Position in cell-centre coordinates, clamped to the grid
	const FVector P = (Location - GridOrigin) / CellSize - FVector(0.5f);
	const float PX = FMath::Clamp(P.X, 0.f, float(NX - 1));
	const float PY = FMath::Clamp(P.Y, 0.f, float(NY - 1));
	const float PZ = FMath::Clamp(P.Z, 0.f, float(NZ - 1));
	const int32 X0 = FMath::FloorToInt(PX), Y0 = FMath::FloorToInt(PY), Z0 = FMath::FloorToInt(PZ);
	const int32 X1 = FMath::Min(X0 + 1, NX - 1), Y1 = FMath::Min(Y0 + 1, NY - 1), Z1 = FMath::Min(Z0 + 1, NZ - 1);
	const float FX = PX - X0, FY = PY - Y0, FZ = PZ - Z0;

	// Trilinear blend of the 8 surrounding cells
	auto C = [&](int32 X, int32 Y, int32 Z) { return CellVariation(WindGrid, NX, NY, NZ, X, Y, Z); };
	const float V00 = FMath::Lerp(C(X0, Y0, Z0), C(X1, Y0, Z0), FX);
	const float V10 = FMath::Lerp(C(X0, Y1, Z0), C(X1, Y1, Z0), FX);
	const float V01 = FMath::Lerp(C(X0, Y0, Z1), C(X1, Y0, Z1), FX);
	const float V11 = FMath::Lerp(C(X0, Y1, Z1), C(X1, Y1, Z1), FX);
	const float VarCm = FMath::Lerp(FMath::Lerp(V00, V10, FY), FMath::Lerp(V01, V11, FY), FZ);

	Variation = VarCm * 0.01f; // m/s
	return FMath::Clamp(Variation / FMath::Max(FullTurbulenceMs, 0.1f), 0.f, 1.f);
}
