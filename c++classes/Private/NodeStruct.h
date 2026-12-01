// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "UObject/NoExportTypes.h"
#include "Engine/DataTable.h"
#include "NodeStruct.generated.h"

 

 USTRUCT()
 struct FArrayOfInt
 {
 GENERATED_USTRUCT_BODY()

 UPROPERTY()
 TArray<int32> Links;
 TArray<int32> LinkIds;


 };