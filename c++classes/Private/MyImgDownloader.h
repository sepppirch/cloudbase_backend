// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "Interfaces/IHttpRequest.h"
#include "Kismet/BlueprintAsyncActionBase.h"
#include "NodeStruct.h"
#include "MyImgDownloader.generated.h"

class UTexture2DDynamic;

//DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FDownloadImageDelegate, const TArray64<uint8>&, RawData);
 


DECLARE_DYNAMIC_MULTICAST_DELEGATE_FourParams(FDownloadImageDelegate, UTexture2DDynamic*, Tex , const TArray<uint8>&, imgData, int32, Width, int32, Height);


UCLASS()

class COLAB_API UMyImgDownloader : public UBlueprintAsyncActionBase
{
	GENERATED_UCLASS_BODY()

public:


	UFUNCTION(BlueprintCallable, meta = (BlueprintInternalUseOnly = "true"), Category = "seppp")
		static UMyImgDownloader* DownloadImage(FString URL ,FString & ourl);


public:


	UPROPERTY(BlueprintAssignable)
		FDownloadImageDelegate OnSuccess;

	UPROPERTY(BlueprintAssignable)
		FDownloadImageDelegate OnFail;


public:

	//static void CallbackHandler(TArray<uint8> img);

	void Start(FString URL);
	
private:
	
	/** Handles image requests coming from the web */
	void HandleImageRequest(FHttpRequestPtr HttpRequest, FHttpResponsePtr HttpResponse, bool bSucceeded);
	
};
