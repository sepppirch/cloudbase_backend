#include "LandscapeLayerLibrary.h"

#include "Engine/Engine.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Landscape.h"
#include "LandscapeProxy.h"
#include "TextureResource.h"

namespace
{
	// RenderWeightmaps packs one layer per channel, so an RGBA8 target holds 4 layers per render
	constexpr int32 LayersPerRender = 4;
}

ALandscape* ULandscapeLayerLibrary::FindLandscapeAtLocation(const UObject* WorldContextObject, FVector Location)
{
	UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::LogAndReturnNull) : nullptr;
	if (!World)
	{
		return nullptr;
	}

	// With World Partition the ALandscape actor has no components itself: look at the loaded proxies
	for (TActorIterator<ALandscapeProxy> It(World); It; ++It)
	{
		ALandscapeProxy* Proxy = *It;
		const FBox Bounds = Proxy->GetComponentsBoundingBox();
		if (Bounds.IsValid
			&& Location.X >= Bounds.Min.X && Location.X <= Bounds.Max.X
			&& Location.Y >= Bounds.Min.Y && Location.Y <= Bounds.Max.Y)
		{
			if (ALandscape* Landscape = Proxy->GetLandscapeActor())
			{
				return Landscape;
			}
		}
	}
	return nullptr;
}

bool ULandscapeLayerLibrary::GetLandscapeLayerWeightsAtLocation(const UObject* WorldContextObject, FVector Location,
	const TArray<FName>& LayerNames, TMap<FName, float>& Weights, ALandscape* Landscape)
{
	Weights.Reset();
	for (const FName& Name : LayerNames)
	{
		Weights.Add(Name, 0.f);
	}

	if (!Landscape)
	{
		Landscape = FindLandscapeAtLocation(WorldContextObject, Location);
	}
	if (!Landscape || LayerNames.Num() == 0)
	{
		return false;
	}

	// 1x1 pixel covering one landscape quad centred on Location (extents are in landscape quads
	// because the transform carries the landscape's scale)
	UTextureRenderTarget2D* Target = NewObject<UTextureRenderTarget2D>(GetTransientPackage());
	Target->RenderTargetFormat = RTF_RGBA8;
	Target->ClearColor = FLinearColor::Transparent;
	Target->bAutoGenerateMips = false;
	Target->InitAutoFormat(1, 1);
	Target->UpdateResourceImmediate(true);

	const FTransform Area(Landscape->GetActorQuat(), Location, Landscape->GetActorScale3D());
	const FBox2D Extents(FVector2D(-0.5, -0.5), FVector2D(0.5, 0.5));

	bool bAnyRendered = false;
	for (int32 First = 0; First < LayerNames.Num(); First += LayersPerRender)
	{
		const int32 Count = FMath::Min(LayersPerRender, LayerNames.Num() - First);
		TArray<FName> Batch(&LayerNames[First], Count);

		if (!Landscape->RenderWeightmaps(Area, Extents, Batch, Target))
		{
			continue;
		}

		FTextureRenderTargetResource* Resource = Target->GameThread_GetRenderTargetResource();
		TArray<FColor> Pixels;
		if (!Resource || !Resource->ReadPixels(Pixels) || Pixels.Num() == 0) // waits for the GPU
		{
			continue;
		}

		// layers go into R, G, B, A in the order they were requested
		const FColor& P = Pixels[0];
		const uint8 Channels[LayersPerRender] = { P.R, P.G, P.B, P.A };
		for (int32 i = 0; i < Count; ++i)
		{
			Weights.Add(Batch[i], Channels[i] / 255.f);
		}
		bAnyRendered = true;
	}

	Target->ReleaseResource();
	return bAnyRendered;
}

float ULandscapeLayerLibrary::GetLandscapeLayerWeightAtLocation(const UObject* WorldContextObject, FVector Location,
	FName LayerName, ALandscape* Landscape)
{
	TMap<FName, float> Weights;
	GetLandscapeLayerWeightsAtLocation(WorldContextObject, Location, { LayerName }, Weights, Landscape);
	const float* Weight = Weights.Find(LayerName);
	return Weight ? *Weight : 0.f;
}
