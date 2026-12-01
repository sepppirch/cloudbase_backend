// Fill out your copyright notice in the Description page of Project Settings.


#include "MyFileActor.h"

// Sets default values
AMyFileActor::AMyFileActor()
{
 	// Set this actor to call Tick() every frame.  You can turn this off to improve performance if you don't need it.
	PrimaryActorTick.bCanEverTick = true;

}

// Called when the game starts or when spawned
void AMyFileActor::BeginPlay()
{
	Super::BeginPlay();
	
}

// Called every frame
void AMyFileActor::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

}
/*
void AMyFileActor::WindowToFront(APlayerController* PC)
{
	//Local Player
	ULocalPlayer* Player = Cast<ULocalPlayer>(PC->Player);
	if (!Player) return;

	//Game Viewport Client
	UGameViewportClient* GameViewport = Cast<UGameViewportClient>(Player->ViewportClient);
	if (!GameViewport) return;

	//Slate Game Window
	TSharedPtr< SWindow > GWSlate = GameViewport->GetWindow();
	if (!GWSlate.IsValid()) return;


	//Native OS Window
	TSharedPtr<FGenericWindow> GW = GWSlate->GetNativeWindow();
	if (!GW.IsValid()) return;

	FGenericWindow* Window = GW.Get();
	Window->HACK_ForceToFront();
}
*/
bool AMyFileActor::FileSaveString(FString SaveTextB, FString FileNameB)
{
	return FFileHelper::SaveStringToFile(SaveTextB, *(FPaths::ProjectDir() + "/content/" + FileNameB), FFileHelper::EEncodingOptions::AutoDetect, &IFileManager::Get(), EFileWrite::FILEWRITE_NoFail); ///Append FILEWRITE_Append
} //StringToSave, PathToFile, FFileHelper::EEncodingOptions::AutoDetect, &IFileManager::Get(), EFileWrite::FILEWRITE_NoFail)

bool AMyFileActor::FileLoadString(FString FileNameA, FString& SaveTextA)
{
	//GLog->Log("Could not open " + FPaths::ProjectDir() + "/content/" + FileNameA);
	//UE_LOG(TB_Log, Error, TEXT(), *FullPath);
	return FFileHelper::LoadFileToString(SaveTextA, *(FPaths::ProjectDir() + "content/" + FileNameA));
}

void AMyFileActor::Dir(FString path, TArray<FString>& files)
{
	//TArray<FString> Files;
	FString FullPathFilename = FPaths::ProjectDir() + "/content/" + path;
	
	return  IFileManager::Get().FindFiles(files, *FullPathFilename, true, false);
}

void AMyFileActor::LoadLinkCSV(FString NameFile, TArray<int32>& Links)
{
	FString FullPath = FPaths::ProjectDir() + "/content/" + NameFile + ".csv";
	//UE_LOG(TB_Log, Log, TEXT("Loading names from %s"), *FullPath);
	TArray<FString> lines;
	FString thisline = "UE4,C++,IS_Awesome";

	TArray<int32> newArray;
	FString test = FString(TEXT("!!!!!"));

	Links.Empty();
	newArray.Empty();


	bool Result = FFileHelper::LoadANSITextFileToStrings(*FullPath, NULL, lines);
	if (!Result)
	{
		//UE_LOG(TB_Log, Error, TEXT("Could not open %s"), *FullPath);
	}
	else
	{
		TArray<FString> lineArray;

		for (int i = 0; i < lines.Num(); i++) {
			lineArray.Empty();
			//thisline = lines[i];
			lines[i].ParseIntoArray(lineArray, TEXT(","), false);
			//newArray.Add(thisline);
			if (lineArray.Num() == 3)
			{
				int32 Int1 = FCString::Atoi(*lineArray[0]);
				int32 Int2 = FCString::Atoi(*lineArray[1]);
				int32 Int3 = FCString::Atoi(*lineArray[2]);

				newArray.Insert(Int2, Int1 * 2);
				newArray.Insert(Int3, Int1 * 2 + 1);


			}

		}

	}
	Links = newArray;
}




void AMyFileActor::LoadNodeCSV(FString NameFile, TArray<float>& Nodes)
{
	FString FullPath = FPaths::ProjectDir() + "/content/" + NameFile + ".csv";
	TArray<FString> lines;
	TArray<float> newArray;
	Nodes.Empty();
	newArray.Empty();

	bool Result = FFileHelper::LoadANSITextFileToStrings(*FullPath, NULL, lines);
	if (!Result)
	{
		//UE_LOG(TB_Log, Error, TEXT("Could not open %s"), *FullPath);
	}
	else
	{


		for (int i = 0; i < lines.Num(); i++) {
			TArray<FString> lineArray;
			lines[i].ParseIntoArray(lineArray, TEXT(","), false);

			if (lineArray.Num() == 10)
			{
				int32 num = FCString::Atoi(*lineArray[0]);
				float Tid = FCString::Atof(*lineArray[2]);
				float Tx = FCString::Atof(*lineArray[3]);
				float Ty = FCString::Atof(*lineArray[4]);
				float Tz = FCString::Atof(*lineArray[5]);
				float Tr = FCString::Atof(*lineArray[6]);
				float Tg = FCString::Atof(*lineArray[7]);
				float Tb = FCString::Atof(*lineArray[8]);
				float Tw = FCString::Atof(*lineArray[9]);

				newArray.Insert(Tid, num * 8);
				newArray.Insert(Tx, num * 8 + 1);
				newArray.Insert(Ty, num * 8 + 2);
				newArray.Insert(Tz, num * 8 + 3);
				newArray.Insert(Tr, num * 8 + 4);
				newArray.Insert(Tg, num * 8 + 5);
				newArray.Insert(Tb, num * 8 + 6);
				newArray.Insert(Tw, num * 8 + 7);


			}

		}

	}
	Nodes = newArray;
}











void  AMyFileActor::LoadLabelFile(FString NameFile, TArray<FLabelStruct>& out) {

	FLabelStruct thisLabel;

	FString FullPath = FPaths::ProjectDir() + "/content/" + NameFile + ".csv";
	TArray<FString> lines;

	out.Empty();


	bool Result = FFileHelper::LoadANSITextFileToStrings(*FullPath, NULL, lines);
	if (!Result)
	{
		//UE_LOG(TB_Log, Error, TEXT("Could not open %s"), *FullPath);
		GLog->Log("Could not open " + FullPath);
	}
	else
	{


		for (int i = 0; i < lines.Num(); i++) {
			TArray<FString> lineArray;
			lines[i].ParseIntoArray(lineArray, TEXT(","), false);

			if (lineArray.Num() == 4)
			{
				FVector thispos;
				float x = FCString::Atof(*lineArray[0]);
				float y = FCString::Atof(*lineArray[1]);
				float z = FCString::Atof(*lineArray[2]);
				FString Text = *lineArray[3];
				//GLog->Log(Text);
				thispos.X = x;
				thispos.Y = y;
				thispos.Z = z;
				thisLabel.loc.Add(x);
				thisLabel.loc.Add(y);
				thisLabel.loc.Add(z);
				thisLabel.text = Text;
				out.Add(thisLabel);
			}
		}
	}
}





void AMyFileActor::AddSelection(TArray<FSelectStruct> A, TArray<FSelectStruct> B, TArray<FSelectStruct>& Result)
{
	for (int i = 0; i < B.Num(); i++)
	{
		int32 index = A.IndexOfByPredicate([&](FSelectStruct x) {return x.id == B[i].id; });

		if (index != INDEX_NONE) //Found, Replace with B
		{
			A[index] = B[i];
		}
		else ///Not Found, Add to A
		{
			A.Add(B[i]);
		}

	}
	Result = A;
}

void AMyFileActor::RemoveSelection(TArray<FSelectStruct> A, TArray<FSelectStruct> B, TArray<FSelectStruct>& Result)
{
	for (int i = 0; i < B.Num(); i++)
	{
		int32 index = A.IndexOfByPredicate([&](FSelectStruct x) {return x.id == B[i].id; });

		if (index != INDEX_NONE) //Found, Replace with B
		{
			A.RemoveAt(index);
		}


	}
	Result = A;
}

void AMyFileActor::ANDSelection(TArray<FSelectStruct> A, TArray<FSelectStruct> B, TArray<FSelectStruct>& Result)
{
	for (int i = 0; i < B.Num(); i++)
	{
		int32 index = A.IndexOfByPredicate([&](FSelectStruct x) {return x.id == B[i].id; });

		if (index != INDEX_NONE) //Found, Replace with B
		{
			Result.Add(B[i]);
		}
	}

}

void AMyFileActor::XORSelection(TArray<FSelectStruct> A, TArray<FSelectStruct> B, TArray<FSelectStruct>& Result)
{
	Result = A;

	for (int i = 0; i < B.Num(); i++)
	{
		int32 index = A.IndexOfByPredicate([&](FSelectStruct x) {return x.id == B[i].id; });

		if (index != INDEX_NONE) //Found, Replace with B
		{
			Result.RemoveAt(index);
		}
		else { Result.Add(B[i]); }
	}

}


void AMyFileActor::ParseNodeList(FString in, TArray<FNodeListStruct>& out, bool& success) {
	//FNodeListArrayStruct temp;
	success = false;

	//FJsonObjectConverter::JsonObjectStringToUStruct(in, &out, 0, 0);
	if (FJsonObjectConverter::JsonArrayStringToUStruct(in, &out, 0, 0) == true) {
		success = true;
	}
	//out = FString::SanitizeFloat(temp.a[0]);
	//out = temp;
}

void AMyFileActor::ParseLinkList(FString in, FLinkListStruct& out, bool& success) {
	//FNodeListArrayStruct temp;
	success = false;

	//FJsonObjectConverter::JsonObjectStringToUStruct(in, &out, 0, 0);
	if (FJsonObjectConverter::JsonObjectStringToUStruct(in, &out, 0, 0) == true) {
		success = true;
	}
	//out = FString::SanitizeFloat(temp.a[0]);
	//out = temp;
}

void AMyFileActor::ParseLabelList(FString in, TArray<FLabelStruct>& out, bool& success) {
	//FNodeListArrayStruct temp;
	success = false;

	//FJsonObjectConverter::JsonObjectStringToUStruct(in, &out, 0, 0);
	if (FJsonObjectConverter::JsonArrayStringToUStruct(in, &out, 0, 0) == true) {
		success = true;
	}
	//out = FString::SanitizeFloat(temp.a[0]);
	//out = temp;
}