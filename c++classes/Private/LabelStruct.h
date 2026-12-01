
#pragma once

#include "UObject/NoExportTypes.h"
#include "Engine/DataTable.h"
#include "LabelStruct.generated.h"

USTRUCT(BlueprintType)
struct FLabelStruct : public FTableRowBase
{
	GENERATED_USTRUCT_BODY()
public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
		TArray <float> loc;
		

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
		FString text;

}; 