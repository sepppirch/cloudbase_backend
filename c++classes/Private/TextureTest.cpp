
// Fill out your copyright notice in the Description page of Project Settings.
#define _CRT_RAND_S
#include "TextureTest.h"
#include "Colab.h"
#include "NodeStruct.h"
#include "IdFreqStruct.h"
#include "LinkStruct.h"
#include "NameFreqStruct.h"
#include "SelectStruct.h"
#include "Math/Vector.h"



#define BLUE 0
#define GREEN 1
#define RED 2
#define ALPHA 3




ATextureTest::ATextureTest(const class FObjectInitializer& PCIP)
{
	PrimaryActorTick.bCanEverTick = true;

}


void ATextureTest::BeginPlay()
{
	Super::BeginPlay();

}

void ATextureTest::EndPlay(const EEndPlayReason::Type EndPlayReason)
{


}



void ATextureTest::PostInitializeComponents()
{
	Super::PostInitializeComponents();

	//SetupTexture();

}


void ATextureTest::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);


}




void ATextureTest::BrushSelectNodeTexture(TArray<uint8> t1, TArray<uint8> t2, TArray<uint8> t1B, TArray<uint8> t2B, const FVector Pos, const float blend, const FVector XRot, const FVector YRot, const FVector ZRot, const float scale, const float tol, const int max, const bool isA, TArray<FIdFreqStruct>& myNodes, bool& success)
{
	success = false;
	float distance = 9999;
	myNodes.Empty();
	//FVector newHit;
	FVector distVec;


	//FString out = Pos.ToString();
	//FString out = FString::FromInt(mArraySize);
	//GLog->Log(out);
	//FVector relPos = Pos - GetActorLocation();

	uint32 len = t1.Num() / 4;
	if (t1.Num() > 0 && t1B.Num() > 0) {

		for (uint32 i = 0; i < len; i++)
		{
			FVector TestPos;
			FVector DistVec1;
			int redC;
			int greenC;
			int blueC;
			int redCl;
			int greenCl;
			int blueCl;

			int redCB;
			int greenCB;
			int blueCB;
			int redClB;
			int greenClB;
			int blueClB;

			redC = t1[i * 4 + BLUE];
			greenC = t1[i * 4 + GREEN];
			blueC = t1[i * 4 + RED];

			redCl = t2[i * 4 + BLUE];
			greenCl = t2[i * 4 + GREEN];
			blueCl = t2[i * 4 + RED];

			redCB = t1B[i * 4 + BLUE];
			greenCB = t1B[i * 4 + GREEN];
			blueCB = t1B[i * 4 + RED];

			redClB = t2B[i * 4 + BLUE];
			greenClB = t2B[i * 4 + GREEN];
			blueClB = t2B[i * 4 + RED];

			float XpartA = (redC * 255 + redCl);
			float YpartA = (greenC * 255 + greenCl);
			float ZpartA = (blueC * 255 + blueCl);

			float XpartB = (redCB * 255 + redClB);
			float YpartB = (greenCB * 255 + greenClB);
			float ZpartB = (blueCB * 255 + blueClB);

			float Xpart = XpartA * (1 - blend) + XpartB * blend;
			float Ypart = YpartA * (1 - blend) + YpartB * blend;
			float Zpart = ZpartA * (1 - blend) + ZpartB * blend;

			FVector A;
			A.X = Xpart / 255 - 128;
			A.Y = Ypart / 255 - 128;
			A.Z = Zpart / 255 - 128;

			FVector XR = A.X * XRot;
			FVector YR = A.Y * YRot;
			FVector ZR = A.Z * ZRot;

			TestPos = (XR + YR + ZR) * scale + GetActorLocation();

			//if (nodeRGB[i * 4 + ALPHA] != 0)   ///pixel is only tested if it is visible
			//{



				DistVec1 = Pos - TestPos;
				/*
				if (i < 10) {
					//FString out = //GetActorLocation().ToString();
					FString out = FString::FromInt(redC);
					GLog->Log(out);
				}
				*/
				if (DistVec1.Size() < tol) {

				
					success = true;
				
					//if ((abs(redC - TPx) < tol) && (abs(greenC - TPy) < tol) && (abs(blueC - TPz) < tol)) {
					/*
					float Xpart = (redC * 255 + redCl); //*scale * XRot;
					float Ypart = (greenC * 255 + greenCl);// *scale * YRot;
					float Zpart = (blueC * 255 + blueCl);// *scale * ZRot;

					newHit.X = Xpart / 255 - 128;
					newHit.Y = Ypart / 255 - 128;
					newHit.Z = Zpart / 255 - 128;

					FVector relativeHit = newHit;

					FVector XR = newHit.X * XRot;
					FVector YR = newHit.Y * YRot;
					FVector ZR = newHit.Z * ZRot;

					newHit = (XR + YR + ZR) * scale + GetActorLocation();
					*/
					FIdFreqStruct newNode;
					newNode.id = i;
					newNode.frequency = DistVec1.Size();
					//newNode.pos = newHit;
					myNodes.Add(newNode);

				
				}
			
		}
		
		
	} //END texture SEARCHLOOP



	
	myNodes.Sort([](const FIdFreqStruct& Lhs, const FIdFreqStruct& Rhs) -> bool {
		return Lhs.frequency < Rhs.frequency;
	});

	if (myNodes.Num() > 20) {
		myNodes.SetNum(max);
	}
	
}

void ATextureTest::ImgToBytearray(UTexture2D* in, TArray<uint8>& out, int32& x, int32& y)
{
	out.Empty();
	x = 0;
	y = 0;

	// texture needs to haVE THESE sETTINGS:
	//in->CompressionSettings = TextureCompressionSettings::TC_VectorDisplacementmap;
	//in->MipGenSettings = TextureMipGenSettings::TMGS_NoMipmaps;
	//in->SRGB = false;

	if (!in || !in->PlatformData || in->PlatformData->Mips.Num() == 0) {
		UE_LOG(LogTemp, Warning, TEXT("ImgToBytearray: no texture data"));
		return;
	}

	// Only uncompressed 8 bit, 4 channel formats can be read byte by byte.
	// (VectorDisplacementmap gives B8G8R8A8; compressed formats like DXT would read as garbage.)
	const EPixelFormat Format = in->PlatformData->PixelFormat;
	if (Format != PF_B8G8R8A8 && Format != PF_R8G8B8A8) {
		UE_LOG(LogTemp, Warning, TEXT("ImgToBytearray: %s has pixel format %s, set Compression Settings to VectorDisplacementmap (RGBA8)"),
			*in->GetName(), GPixelFormats[Format].Name);
		return;
	}
	const bool bBGRA = Format == PF_B8G8R8A8;

	FTexture2DMipMap& Mip = in->PlatformData->Mips[0];
	const uint8* Pixels = static_cast<const uint8*>(Mip.BulkData.Lock(LOCK_READ_ONLY));
	if (!Pixels) {
		Mip.BulkData.Unlock();
		UE_LOG(LogTemp, Warning, TEXT("ImgToBytearray: %s has no CPU pixel data"), *in->GetName());
		return;
	}

	x = Mip.SizeX;
	y = Mip.SizeY;
	const int32 NumPixels = x * y;
	out.SetNumUninitialized(NumPixels * 4);

	// Output is always R, G, B, A per pixel; alpha is copied as it is
	for (int32 c = 0; c < NumPixels; c++) {
		const uint8* P = Pixels + c * 4;
		uint8* O = out.GetData() + c * 4;
		O[0] = bBGRA ? P[2] : P[0];
		O[1] = P[1];
		O[2] = bBGRA ? P[0] : P[2];
		O[3] = P[3];
	}

	Mip.BulkData.Unlock();
	in->UpdateResource();
}



void ATextureTest::ReadNode(TArray<uint8> t1, TArray<uint8> t2, TArray<uint8> t1B, TArray<uint8> t2B, const int in, const float scale, const float blend, const FVector XRot, const FVector YRot, const FVector ZRot, FVector& out)
{
	if (t1.Num() > 0 && t1B.Num() > 0){

		int i = in;
		out = { 0.0, 0.0, 0.0 };
		int redC;
		int greenC;
		int blueC;
		int redCl;
		int greenCl;
		int blueCl;

		int redCB;
		int greenCB;
		int blueCB;
		int redClB;
		int greenClB;
		int blueClB;

		redC = t1[i * 4 + BLUE];
		greenC = t1[i * 4 + GREEN];
		blueC = t1[i * 4 + RED];

		redCl = t2[i * 4 + BLUE];
		greenCl = t2[i * 4 + GREEN];
		blueCl = t2[i * 4 + RED];

		redCB = t1B[i * 4 + BLUE];
		greenCB = t1B[i * 4 + GREEN];
		blueCB = t1B[i * 4 + RED];

		redClB = t2B[i * 4 + BLUE];
		greenClB = t2B[i * 4 + GREEN];
		blueClB = t2B[i * 4 + RED];
 
		float XpartA = (redC * 255 + redCl); 
		float YpartA = (greenC * 255 + greenCl);
		float ZpartA = (blueC * 255 + blueCl);

		float XpartB = (redCB * 255 + redClB);
		float YpartB = (greenCB * 255 + greenClB);
		float ZpartB = (blueCB * 255 + blueClB);

		float Xpart = XpartA * (1 - blend) + XpartB * blend;
		float Ypart = YpartA * (1 - blend) + YpartB * blend;
		float Zpart = ZpartA * (1 - blend) + ZpartB * blend;

		FVector A;
		A.X = Xpart / 255 - 128;
		A.Y = Ypart / 255 - 128;
		A.Z = Zpart / 255 - 128;

		FVector XR = A.X * XRot;
		FVector YR = A.Y * YRot;
		FVector ZR = A.Z * ZRot;

		out = (XR + YR + ZR) * scale + GetActorLocation();
	}

}

void ATextureTest::ReadTexXY(TArray<uint8> in, const float x, const float y, const int w, const int h, int32& r, int32& g, int32& b, int32& i, int32& a) {


	i = int(x * w) + int(y * w) * h;

	if (i >-1 && i < in.Num() / 4) {
		b = in[i * 4 + BLUE];
		g = in[i * 4 + GREEN];
		r = in[i * 4 + RED];
		a = in[i * 4 + ALPHA];
	}
	else {
		b = 0;
		g = 0;
		r = 0;
		a = 0;
	}
	 

}
