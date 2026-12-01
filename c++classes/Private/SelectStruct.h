
#pragma once

#include "UObject/NoExportTypes.h"
#include "Engine/DataTable.h"
#include "SelectStruct.generated.h"

USTRUCT(BlueprintType)
struct FSelectStruct : public FTableRowBase
{
	GENERATED_USTRUCT_BODY()
public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
		int32 id;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
		FColor col;


}; 