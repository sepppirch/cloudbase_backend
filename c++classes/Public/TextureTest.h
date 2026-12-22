// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Engine/StaticMeshActor.h"
//#include "stdlib.h"
//#include <cmath>
//#include "Math/Vector.h"
#include "Engine/DataTable.h"
#include "WireStruct.h"
#include "NodeStruct.h"
#include "IdFreqStruct.h"
#include "LinkStruct.h"
#include "LinkListStruct.h"
#include "NameFreqStruct.h"
#include "NodeListStruct.h"
#include "NodeListArrayStruct.h"
#include "SelectStruct.h"




#include "TextureTest.generated.h"


UCLASS()
class COLAB_API ATextureTest : public AStaticMeshActor
{
	GENERATED_BODY()


public:



	UFUNCTION(BlueprintCallable, Category = "Seppp")
		void BrushSelectNodeTexture(TArray<uint8> t1, TArray<uint8> t2, TArray<uint8> t1B, TArray<uint8> t2B, const FVector Pos, const float blend, const FVector XRot, const FVector YRot, const FVector ZRot, const float scale, const float tol, const int max, const bool isA, TArray<FIdFreqStruct>& myNodes, bool& success);
	
	UFUNCTION(BlueprintCallable, Category = "Seppp")
		void ReadNode(TArray<uint8> t1, TArray<uint8> t2, TArray<uint8> t1B, TArray<uint8> t2B, const int in, const float scale, const float blend, const FVector XRot, const FVector YRot, const FVector ZRot, FVector& out);

	UFUNCTION(BlueprintCallable, Category = "seppp")
		void ImgToBytearray(UTexture2D* in, TArray<uint8>& out, int32& x, int32& y);

	UFUNCTION(BlueprintCallable, Category = "seppp")
		void ReadTexXY(TArray<uint8> in, const float x, const float y, const int w, const int h, int32& r, int32& g, int32& b, int32& i, int32& a);


private:



	ATextureTest(const class FObjectInitializer& PCIP);

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void PostInitializeComponents() override;

	virtual void Tick(float DeltaTime) override;

	


};

