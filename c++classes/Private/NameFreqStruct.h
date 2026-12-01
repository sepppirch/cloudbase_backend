#pragma once

#include "UObject/NoExportTypes.h"
#include "Engine/DataTable.h"
#include "NameFreqStruct.generated.h"

USTRUCT(BlueprintType)
struct FNameFreqStruct : public FTableRowBase
{
	GENERATED_USTRUCT_BODY()
public:


	UPROPERTY(EditAnywhere, BlueprintReadWrite)
		FString name;
    
    UPROPERTY(EditAnywhere, BlueprintReadWrite)
		int freq;

}; 