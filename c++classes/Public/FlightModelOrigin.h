#pragma once

#include "CoreMinimal.h"
#include "Engine/Engine.h"
#include "Engine/World.h"

/**
 * World origin rebasing support for the flight models.
 *
 * When the world origin moves, UE shifts every actor by -(NewOrigin - OldOrigin). The flight states are plain
 * structs, so their Location would keep the old coordinates; putting the actor there again re-triggers rebasing
 * every frame and the world "slides away". Track() applies the same shift to the state.
 */
namespace FlightModelOrigin
{
	/** Call at the start of every Step. Location is shifted when the world origin has moved since the last call. */
	inline void Track(const UObject* WorldContextObject, FVector& Location, FIntVector& StoredOrigin, bool& bOriginSet)
	{
		const UWorld* World = (GEngine && WorldContextObject)
			? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull)
			: nullptr;
		if (!World)
		{
			return;
		}

		const FIntVector Origin = World->OriginLocation;
		if (bOriginSet && Origin != StoredOrigin)
		{
			Location -= FVector(Origin - StoredOrigin);
		}
		StoredOrigin = Origin;
		bOriginSet = true;
	}

	/** Height above the original (un-rebased) world origin, in metres. */
	inline float AbsoluteHeightM(const FVector& Location, const FIntVector& StoredOrigin)
	{
		return (Location.Z + static_cast<float>(StoredOrigin.Z)) * 0.01f;
	}
}
