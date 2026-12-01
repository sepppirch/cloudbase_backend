
#pragma once

#include "UObject/NoExportTypes.h"
#include "Math/Color.h"
#include "Engine/DataTable.h"
#include "LinkListStruct.generated.h"

USTRUCT(BlueprintType)
struct FLinkListStruct : public FTableRowBase
{
	GENERATED_USTRUCT_BODY()
public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
		FString name;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
		TArray<int32> start;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
		TArray<int32> end;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
		TArray<FColor> col;
 

}; 