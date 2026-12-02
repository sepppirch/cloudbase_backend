#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

/**
 * Small helpers for the *ParamsFromJson converters of the flight models.
 * Needs "Json" in PublicDependencyModuleNames of the module's .Build.cs.
 */
namespace FlightModelJson
{
	/** Parses a JSON object string. Returns false (and logs) when it is not valid JSON. */
	inline bool Parse(const FString& JsonString, TSharedPtr<FJsonObject>& OutJson, const TCHAR* Caller)
	{
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonString);
		if (!FJsonSerializer::Deserialize(Reader, OutJson) || !OutJson.IsValid())
		{
			UE_LOG(LogTemp, Warning, TEXT("%s: invalid JSON: %s"), Caller, *JsonString.Left(200));
			return false;
		}
		return true;
	}

	/** The main FLY button sends the whole task with the aircraft nested ({"wingsuit": {...}, ...}). */
	inline TSharedPtr<FJsonObject> Section(const TSharedPtr<FJsonObject>& Json, const TCHAR* Key)
	{
		const TSharedPtr<FJsonObject>* Nested = nullptr;
		if (Json.IsValid() && Json->TryGetObjectField(Key, Nested) && Nested && Nested->IsValid())
		{
			return *Nested;
		}
		return Json;
	}

	/** Reads a number and clamps it to [Min, Max]. Missing / non-numeric fields keep Field unchanged. */
	inline void ReadFloat(const TSharedPtr<FJsonObject>& Obj, const TCHAR* Key, float& Field, float Min, float Max)
	{
		double Value = 0.0;
		if (Obj.IsValid() && Obj->TryGetNumberField(Key, Value))
		{
			const float F = static_cast<float>(Value);
			if (FMath::IsFinite(F))
			{
				Field = FMath::Clamp(F, Min, Max);
			}
		}
	}

	/** Reads true / false (a number counts as true when not 0). */
	inline void ReadBool(const TSharedPtr<FJsonObject>& Obj, const TCHAR* Key, bool& Field)
	{
		if (!Obj.IsValid())
		{
			return;
		}
		bool B = false;
		double D = 0.0;
		if (Obj->TryGetBoolField(Key, B))
		{
			Field = B;
		}
		else if (Obj->TryGetNumberField(Key, D))
		{
			Field = D != 0.0;
		}
	}

	/** Reads {"X":..,"Y":..,"Z":..} or [x, y, z]; each component clamped to [Min, Max]. */
	inline void ReadVector(const TSharedPtr<FJsonObject>& Obj, const TCHAR* Key, FVector& Field, const FVector& Min, const FVector& Max)
	{
		if (!Obj.IsValid())
		{
			return;
		}
		const TSharedPtr<FJsonObject>* V = nullptr;
		const TArray<TSharedPtr<FJsonValue>>* A = nullptr;
		if (Obj->TryGetObjectField(Key, V) && V && V->IsValid())
		{
			ReadFloat(*V, TEXT("X"), Field.X, Min.X, Max.X);
			ReadFloat(*V, TEXT("Y"), Field.Y, Min.Y, Max.Y);
			ReadFloat(*V, TEXT("Z"), Field.Z, Min.Z, Max.Z);
		}
		else if (Obj->TryGetArrayField(Key, A) && A && A->Num() == 3)
		{
			for (int32 i = 0; i < 3; ++i)
			{
				double D = 0.0;
				if ((*A)[i].IsValid() && (*A)[i]->TryGetNumber(D) && FMath::IsFinite(static_cast<float>(D)))
				{
					Field[i] = FMath::Clamp(static_cast<float>(D), Min[i], Max[i]);
				}
			}
		}
	}
}
