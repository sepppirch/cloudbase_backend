
#pragma once

#include "UObject/NoExportTypes.h"
#include "Engine/DataTable.h"
#include "LinkStruct.generated.h"

USTRUCT(BlueprintType)
struct FLinkStruct : public FTableRowBase
{
	GENERATED_USTRUCT_BODY()
public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
		int32 start;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
		int32 end;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
		float frequency;

 

}; 