// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "UObject/NoExportTypes.h"
#include "Engine/DataTable.h"
#include "IdFreqStruct.generated.h"

/**
*

UCLASS()
class DYNAMICTEXTURESAMPLE_API UNodeStruct : public UObject
{
GENERATED_BODY()




};
*/

USTRUCT(BlueprintType)
struct FIdFreqStruct : public FTableRowBase
{
	GENERATED_USTRUCT_BODY()
public:

 
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
		int32 id;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
		float frequency;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
		FVector pos;

 



}; 