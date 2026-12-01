// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Components/SynthComponent.h"
#include "DSP/Osc.h"
#include "VarioSynthComponent.generated.h"

// ========================================================================
// UVarioSynthComponent
// Synth component class which implements USynthComponent
// This is a simple hello-world type example which generates a sine-wave
// tone using a DSP oscillator class and implements a single function to set
// the frequency. To enable example:
// 1. Ensure "SignalProcessing" is added to project's .Build.cs in PrivateDependencyModuleNames
// 2. Enable macro below that includes code utilizing SignalProcessing Oscilator
// ========================================================================


/** Sound design of the vario. */
USTRUCT(BlueprintType)
struct FVarioSoundSettings
{
	GENERATED_BODY()

		// --- Thresholds ---
		/** Beeping starts at this climb rate (m/s) */
		UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vario") float LiftThreshold = 0.1f;
	/** Sink alarm starts at this (negative) climb rate (m/s) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vario") float SinkThreshold = -2.f;

	// --- Climb tone ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vario|Climb") float ClimbBaseFrequency = 700.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vario|Climb") float ClimbFrequencyPerMs = 120.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vario|Climb") float MaxFrequency = 1600.f;
	/** Beeps per second at the lift threshold */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vario|Climb") float BeepRateAtThreshold = 1.6f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vario|Climb") float BeepRatePerMs = 1.2f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vario|Climb") float MaxBeepRate = 9.f;
	/** Fraction of each beep cycle the tone is on */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vario|Climb", meta = (ClampMin = "0.05", ClampMax = "0.95"))
		float BeepDutyCycle = 0.55f;

	// --- Sink tone (continuous) ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vario|Sink") float SinkBaseFrequency = 420.f;
	/** Frequency drops by this much per m/s of extra sink */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vario|Sink") float SinkFrequencyPerMs = 40.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vario|Sink") float MinFrequency = 180.f;

	// --- General ---
	/** Smoothing time constant of the climb rate (s), like a real vario's damping setting */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vario") float Damping = 0.35f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vario", meta = (ClampMin = "0", ClampMax = "1"))
		float Volume = 0.4f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vario") bool bMuted = false;
	/** Turn off the sink alarm (climb beeps only) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vario") bool bSinkAlarm = true;
};

/**
 * Procedural vario: beeps in lift, continuous tone in strong sink.
 * Add to the glider pawn and call SetClimbRate every tick.
 */
UCLASS(ClassGroup = (Synth), meta = (BlueprintSpawnableComponent))
class COLAB_API UVarioSynthComponent : public USynthComponent
{
	GENERATED_BODY()

public:
	UVarioSynthComponent(const FObjectInitializer& ObjectInitializer);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vario")
		FVarioSoundSettings Settings;

	/** Climb rate in m/s (e.g. Telemetry.VarioMs). Also applies any changes made to Settings. */
	UFUNCTION(BlueprintCallable, Category = "Vario")
		void SetClimbRate(float ClimbRateMs);

	UFUNCTION(BlueprintCallable, Category = "Vario")
		void SetVarioMuted(bool bMuted);

protected:
	virtual bool Init(int32& SampleRate) override;
	virtual int32 OnGenerateAudio(float* OutAudio, int32 NumSamples) override;

private:
	void PushToAudioThread();

	// Game-thread copy of the last climb rate
	float GameClimbRate = 0.f;

	// --- Audio-thread state (only touched in OnGenerateAudio / synth commands) ---
	FVarioSoundSettings AudioSettings;
	float TargetClimb = 0.f;
	float SmoothedClimb = 0.f;
	float Frequency = 700.f;
	float Phase = 0.f;
	float BeepPhase = 0.f;
	float Envelope = 0.f;
	bool bWasClimbing = false;
	int32 SampleRateHz = 48000;
};