// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "UObject/NoExportTypes.h"
#include "Engine/DataTable.h"
#include "NodeListStruct.generated.h"

 

 USTRUCT(BlueprintType)
 struct FNodeListStruct : public FTableRowBase
 {
 GENERATED_USTRUCT_BODY()
 public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	TArray <float> v; // x,y,z,r,g,b,a
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	TArray <FString> a; // annotations
 };