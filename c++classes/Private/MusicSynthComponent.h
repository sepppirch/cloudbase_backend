#pragma once

#include "CoreMinimal.h"
#include "Components/SynthComponent.h"
#include "MusicSynthComponent.generated.h"

USTRUCT(BlueprintType)
struct FMusicSettings
{
	GENERATED_BODY()

		// --- Mix ---
		UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Music", meta = (ClampMin = "0", ClampMax = "1"))
		float Volume = 0.6f;
	/** 1 = as designed, 0 = off, up to 2 = louder */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Music|Instruments", meta = (ClampMin = "0", ClampMax = "2"))
		float PadVolume = 1.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Music|Instruments", meta = (ClampMin = "0", ClampMax = "2"))
		float BassVolume = 1.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Music|Instruments", meta = (ClampMin = "0", ClampMax = "2"))
		float MelodyVolume = 1.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Music|Instruments", meta = (ClampMin = "0", ClampMax = "2"))
		float DrumVolume = 1.f;

	// --- Space ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Music|Effects", meta = (ClampMin = "0", ClampMax = "1"))
		float ReverbMix = 0.35f;
	/** Echo on the melody */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Music|Effects", meta = (ClampMin = "0", ClampMax = "1"))
		float EchoMix = 0.35f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Music|Effects", meta = (ClampMin = "0", ClampMax = "0.9"))
		float EchoFeedback = 0.4f;

	// --- Composition ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Music|Composition") float Tempo = 72.f;
	/** MIDI note of the key's root (50 = D3). Progression: i - VI - III - VII (minor) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Music|Composition") int32 RootNote = 50;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Music|Composition", meta = (ClampMin = "1"))
		int32 BarsPerChord = 2;
	/** How slowly the music follows intensity changes (s) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Music|Composition") float IntensitySmoothing = 3.f;
	/** Random seed for the melody / variations (applied when the component starts) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Music|Composition") int32 Seed = 7;
};

/**
 * Generative ambient music: pad, bass, pentatonic melody, drums, echo and reverb.
 * Intensity 0 = calm and minimal, 1 = epic (bright pad, arpeggios, sub bass, drums).
 */
UCLASS(ClassGroup = (Synth), meta = (BlueprintSpawnableComponent))
class COLAB_API UMusicSynthComponent : public USynthComponent
{
	GENERATED_BODY()

public:
	UMusicSynthComponent(const FObjectInitializer& ObjectInitializer);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Music")
		FMusicSettings Settings;

	/** 0 = calm, 1 = epic. Smoothed over Settings.IntensitySmoothing. Also applies changes made to Settings. */
	UFUNCTION(BlueprintCallable, Category = "Music")
		void SetIntensity(float NewIntensity);

	/** Per-instrument volume: 1 = as designed, 0 = off, up to 2 = louder. */
	/** Per-instrument volume: 1 = as designed, 0 = off, up to 2 = louder. */
	UFUNCTION(BlueprintCallable, Category = "Music")
		void SetInstrumentVolumes(float PadLevel = 1.f, float BassLevel = 1.f, float MelodyLevel = 1.f, float DrumLevel = 1.f);

	UFUNCTION(BlueprintCallable, Category = "Music")
		void SetMasterVolume(float NewVolume);

	/** 1 at/below EpicBelowM above terrain, 0 at/above CalmAboveM, smooth in between. */
	UFUNCTION(BlueprintPure, Category = "Music")
		static float IntensityFromTerrainClearance(float HeightAboveTerrainM, float EpicBelowM = 30.f, float CalmAboveM = 300.f);

protected:
	virtual bool Init(int32& SampleRate) override;
	virtual int32 OnGenerateAudio(float* OutAudio, int32 NumSamples) override;

private:
	struct FSvf
	{
		float Ic1 = 0.f, Ic2 = 0.f, A1 = 0.f, A2 = 0.f, A3 = 0.f;
		void Set(float Cutoff, float Q, float SampleRate);
		float Lowpass(float X);
	};

	struct FComb
	{
		TArray<float> Buf;
		int32 Index = 0;
		float Store = 0.f;
		float Tick(float X, float Feedback, float Damp);
	};

	struct FAllpass
	{
		TArray<float> Buf;
		int32 Index = 0;
		float Tick(float X);
	};

	struct FPluck
	{
		bool bOn = false;
		float Freq = 0.f, Phase = 0.f, Env = 0.f, Decay = 0.f, Pan = 0.5f;
	};

	struct FDrum
	{
		bool bOn = false;
		int32 T = 0;
		float Amp = 0.f, Phase = 0.f;
	};

	void PushToAudioThread();
	void ChordNotes(int32 Index, int32 OutNotes[4], int32& OutBass) const;
	void SetChord(int32 Index, bool bSnap);
	void TriggerPluck(int32 Note, float Velocity);
	void TriggerDrum(float Amp);
	void RunSequencer(int64 StepIndex);
	void EnsureDelay();

	float GameIntensity = 0.f;

	// --- Audio-thread state ---
	FMusicSettings AudioSettings;
	FRandomStream Rng;
	float TargetIntensity = 0.f;
	float Intensity = 0.f;
	float OctaveMix = 0.f;
	float Grit = 0.f;

	float PadFreq[4] = { 0.f, 0.f, 0.f, 0.f };
	float PadTarget[4] = { 0.f, 0.f, 0.f, 0.f };
	float PadPhase[4][4] = {};
	float BassFreq = 0.f, BassTarget = 0.f, BassPhase = 0.f, SubPhase = 0.f;
	int32 PulseSamples = 0;

	FPluck Plucks[8];
	FDrum Drums[4];
	FSvf PadFilter[2];
	FComb Combs[2][4];
	FAllpass Allpasses[2][2];
	TArray<float> DelayL;
	TArray<float> DelayR;
	int32 DelayIndex = 0;

	double StepPhase = 0.0;
	int64 Step = -1;
	int32 Chord = -1;
	double TimeSeconds = 0.0;
	int32 SampleRateHz = 48000;
};