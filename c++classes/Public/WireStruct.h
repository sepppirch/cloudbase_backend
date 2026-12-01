// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "UObject/NoExportTypes.h"
#include "Engine/DataTable.h"
#include "WireStruct.generated.h"

/**
*

UCLASS()
class DYNAMICTEXTURESAMPLE_API UNodeStruct : public UObject
{
GENERATED_BODY()




};
*/

USTRUCT(BlueprintType)
struct FWireStruct : public FTableRowBase
{
	GENERATED_USTRUCT_BODY()
public:

 
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
		int32 start;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
		int32 end;



}; 