// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "LabelStruct.h"
#include "SelectStruct.h"
#include "NodeListStruct.h"
#include "LinkListStruct.h"
#include "LabelStruct.h"
#include "Runtime/JsonUtilities/Public/JsonObjectConverter.h"
#include "MyFileActor.generated.h"

UCLASS()
class COLAB_API AMyFileActor : public AActor
{
	GENERATED_BODY()
	
public:	
	// Sets default values for this actor's properties
	AMyFileActor();

protected:
	// Called when the game starts or when spawned
	virtual void BeginPlay() override;

public:	
 
	// Called every frame
	virtual void Tick(float DeltaTime) override;

	UFUNCTION(BlueprintCallable, Category = "save")
		static bool FileSaveString(FString SaveTextB, FString FileNameB);

	UFUNCTION(BlueprintCallable, Category = "save")
		static void Dir(FString path, TArray<FString>& files);
	/*
	UFUNCTION(BlueprintCallable, Category = "save")
		static void WindowToFront(APlayerController* PC);
*/
	UFUNCTION(BlueprintCallable, Category = "save")
		static bool FileLoadString(FString FileNameA, FString& SaveTextA);

	UFUNCTION(BlueprintCallable, Category = "save")
		static void LoadLinkCSV(FString NameFile, TArray<int32>& Links);

	UFUNCTION(BlueprintCallable, Category = "save")
		static void LoadNodeCSV(FString NameFile, TArray<float>& Nodes);

	UFUNCTION(BlueprintCallable, Category = "save")
		static void LoadLabelFile(FString NameFile, TArray<FLabelStruct>& out);

	UFUNCTION(BlueprintCallable, Category = "save")
		static void AddSelection(TArray<FSelectStruct> A, TArray<FSelectStruct> B, TArray<FSelectStruct>& Result);

	UFUNCTION(BlueprintCallable, Category = "save")
		static void RemoveSelection(TArray<FSelectStruct> A, TArray<FSelectStruct> B, TArray<FSelectStruct>& Result);

	UFUNCTION(BlueprintCallable, Category = "save")
		static void ANDSelection(TArray<FSelectStruct> A, TArray<FSelectStruct> B, TArray<FSelectStruct>& Result);

	UFUNCTION(BlueprintCallable, Category = "save")
		static void XORSelection(TArray<FSelectStruct> A, TArray<FSelectStruct> B, TArray<FSelectStruct>& Result);

	UFUNCTION(BlueprintCallable, Category = "Json")
		static void ParseNodeList(FString in, TArray<FNodeListStruct>& out, bool& success);

	UFUNCTION(BlueprintCallable, Category = "Json")
		static void ParseLinkList(FString in, FLinkListStruct& out, bool& success);

	UFUNCTION(BlueprintCallable, Category = "Json")
		static void ParseLabelList(FString in, TArray<FLabelStruct>& out, bool& success);
};
