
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
	
	// texture needs to haVE THESE sETTINGS:
	//in->CompressionSettings = TextureCompressionSettings::TC_VectorDisplacementmap;
	//in->MipGenSettings = TextureMipGenSettings::TMGS_NoMipmaps;
	//in->SRGB = false;

	FTexture2DMipMap* MyMipMap = &in->PlatformData->Mips[0];
	FByteBulkData* RawImageData = &MyMipMap->BulkData;
	uint8* Pixels = static_cast<uint8*>(RawImageData->Lock(LOCK_READ_ONLY));

	x = in->GetSizeX();
	y = in->GetSizeY();

	for (int c = 0; c < (x * y); c++) {

		// sort to RGBA
		
		out.Add(Pixels[c * 4 + 2]);
		out.Add(Pixels[c * 4 + 1]);
		out.Add(Pixels[c * 4]);
		out.Add(Pixels[c * 4 + 3]);

	}

	in->PlatformData->Mips[0].BulkData.Unlock();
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

void ATextureTest::ReadTexXY(TArray<uint8> in, const float x, const float y, const int w, const int h, int32& r, int32& g, int32& b, int32& i) {
	 
	 
	i = int(x * w) + int(y * w) * h;

	if (i >-1 && i < in.Num() / 4) {
		b = in[i * 4 + BLUE];
		g = in[i * 4 + GREEN];
		r = in[i * 4 + RED];
	}
	else {
		b = 0;
		g = 0;
		r = 0;
	}
	 

}
