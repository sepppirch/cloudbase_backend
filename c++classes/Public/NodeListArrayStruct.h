// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "UObject/NoExportTypes.h"
#include "Engine/DataTable.h"
#include "NodeListStruct.h"
#include "NodeListArrayStruct.generated.h"

 

 USTRUCT(BlueprintType)
 struct FNodeListArrayStruct : public FTableRowBase
 {
 GENERATED_USTRUCT_BODY()
 public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	TArray <FNodeListStruct> nodes;

 };