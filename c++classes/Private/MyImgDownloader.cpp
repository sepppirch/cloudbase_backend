// Fill out your copyright notice in the Description page of Project Settings.


#include "MyImgDownloader.h"
#include "Modules/ModuleManager.h"
#include "Engine/Texture2D.h"
#include "Engine/Texture2DDynamic.h"
#include "IImageWrapper.h"
#include "NodeStruct.h"
#include "IImageWrapperModule.h"
#include "Interfaces/IHttpResponse.h"
#include "HttpModule.h"

/*Following problem:
* This code downloads an image from web, converts it to a texture for use in the game engine (in VRam i suppose?)
* I need to also return the imagedata as a TArray<uint8> so i added "TArray<uint8>, RawData"  to the h file 
here: DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FDownloadImageDelegate, UTexture2DDynamic*, OutTexture, TArray<uint8>, RawData)
Output node shows up in Blueprints and i can fill and return the array from UMyImgDownloader::HandleImageRequest() around line 170
BUT im Unable to return the variable from inside WriteRawToTexture_RenderThread()
void WriteRawToTexture_RenderThread() is called by UMyImgDownloader::HandleImageRequest (they are not in the same namespace) as an async task what i suspect to cause the problem.
however in the original function they manage to return a texture from that function and populate it to the bp node.





*/




#if !UE_SERVER

 


 

void WriteRawToTexture_RenderThread(FTexture2DDynamicResource* TextureResource, TArray64<uint8>* RawData, bool bUseSRGB = true)
{
	check(IsInRenderingThread());

	FRHITexture2D* TextureRHI = TextureResource->GetTexture2DRHI();

	int32 Width = TextureRHI->GetSizeX();
	int32 Height = TextureRHI->GetSizeY();
 
	FString out = FString::FromInt(Width) + " x " + FString::FromInt(Height);
	GLog->Log(out);

	uint32 DestStride = 0;
	uint8* DestData = reinterpret_cast<uint8*>(RHILockTexture2D(TextureRHI, 0, RLM_WriteOnly, DestStride, false, false));

	//TArray<uint8> tempA;

	for (int32 y = 0; y < Height; y++)
	{
		uint8* DestPtr = &DestData[((int64)Height - 1 - y) * DestStride];

		const FColor* SrcPtr = &((FColor*)(RawData->GetData()))[((int64)Height - 1 - y) * Width];
		for (int32 x = 0; x < Width; x++)
		{
			*DestPtr++ = SrcPtr->B;
			*DestPtr++ = SrcPtr->G;
			*DestPtr++ = SrcPtr->R;
			*DestPtr++ = SrcPtr->A;
			SrcPtr++;

			//tempA.Add(SrcPtr->B);

		}
	}

 
	//UMyImgDownloader::CallbackHandler(tempA);
	RHIUnlockTexture2D(TextureRHI, 0, false, false);
	delete RawData;

}

#endif




UMyImgDownloader::UMyImgDownloader(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	if (HasAnyFlags(RF_ClassDefaultObject) == false)
	{
	 
		AddToRoot();
	}
}





UMyImgDownloader* UMyImgDownloader::DownloadImage(FString URL, FString & ourl)
{
	UMyImgDownloader* DownloadTask = NewObject<UMyImgDownloader>();

	DownloadTask->Start(URL);
	ourl = URL;
	return DownloadTask;

}




void  UMyImgDownloader::Start(FString URL)
{
#if !UE_SERVER
	// Create the Http request and add to pending request list
	TSharedRef<IHttpRequest, ESPMode::ThreadSafe > HttpRequest= FHttpModule::Get().CreateRequest();
	HttpRequest->OnProcessRequestComplete().BindUObject(this, &UMyImgDownloader::HandleImageRequest);
	HttpRequest->SetURL(URL);
	HttpRequest->SetVerb(TEXT("GET"));
	HttpRequest->ProcessRequest();
#else
	// On the server we don't execute fail or success we just don't fire the request.
	RemoveFromRoot();
#endif
}

/*

void UMyImgDownloader::CallbackHandler(TArray<uint8> img) {
	FString out1 = "callback " + FString::FromInt(img.Num());
	GLog->Log(out1);
}



*/









void  UMyImgDownloader::HandleImageRequest(FHttpRequestPtr HttpRequest, FHttpResponsePtr HttpResponse, bool bSucceeded)
{

#if !UE_SERVER

	TArray<uint8> temp;
	temp.Empty();

	RemoveFromRoot();

	if (bSucceeded && HttpResponse.IsValid() && HttpResponse->GetContentLength() > 0)
	{
		IImageWrapperModule& ImageWrapperModule = FModuleManager::LoadModuleChecked<IImageWrapperModule>(FName("ImageWrapper"));
		TSharedPtr<IImageWrapper> ImageWrappers[3] =
		{
			ImageWrapperModule.CreateImageWrapper(EImageFormat::PNG),
			ImageWrapperModule.CreateImageWrapper(EImageFormat::JPEG),
			ImageWrapperModule.CreateImageWrapper(EImageFormat::BMP),
		};

		for (auto ImageWrapper : ImageWrappers)
		{
			if (ImageWrapper.IsValid() && ImageWrapper->SetCompressed(HttpResponse->GetContent().GetData(), HttpResponse->GetContentLength()))
			{
				TArray64<uint8>* RawData = new TArray64<uint8>();   //  THIS WORKS
				

				const ERGBFormat InFormat = ERGBFormat::BGRA;
				if (ImageWrapper->GetRaw(InFormat, 8, *RawData))
				{
					

					for (int c = 0; c < (RawData->Num() / 4); c++) {

						const FColor* SrcPtr = &((FColor*)(RawData->GetData()))[c];
						uint8 B = SrcPtr->B;
						uint8 R = SrcPtr->R;
						uint8 G = SrcPtr->G;
						uint8 A = SrcPtr->A;
						// sort to RGBA?
						temp.Add(R);
						temp.Add(G);
						temp.Add(B);
						temp.Add(A);

					}


					int32 W = ImageWrapper->GetWidth();
					int32 H = ImageWrapper->GetHeight();
 
					
					if (UTexture2DDynamic* Texture = UTexture2DDynamic::Create(ImageWrapper->GetWidth(), ImageWrapper->GetHeight()))
					{
						Texture->SRGB = false;
						Texture->CompressionSettings = TC_VectorDisplacementmap;
						//THIS CAUSED A PACKAGING ERROR ON 4.25//    Texture->MipGenSettings = TextureMipGenSettings::TMGS_NoMipmaps;
						Texture->Filter = TF_Nearest;
						//Texture->MipGenSettings = TextureMipGenSettings::TMGS_Unfiltered;
						Texture->UpdateResource();

						FTexture2DDynamicResource* TextureResource = static_cast<FTexture2DDynamicResource*>(Texture->Resource);
						ENQUEUE_RENDER_COMMAND(FWriteRawDataToTexture)(
							[TextureResource, RawData](FRHICommandListImmediate& RHICmdList)
						{
							WriteRawToTexture_RenderThread(TextureResource, RawData);
						});



					
						OnSuccess.Broadcast(Texture, temp, W, H);
						return;
					}
					

				}
			}
		}
	}

	OnFail.Broadcast(0, temp, 0 , 0);

#endif
}

