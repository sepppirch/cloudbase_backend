#pragma once

#include "CoreMinimal.h"
#include "Components/SynthComponent.h"
#include "WindSynthComponent.generated.h"


/** Sound design of the wind. Tune per aircraft (open cockpit = loud and bright, closed canopy = quiet and dull). */
USTRUCT(BlueprintType)
struct FWindSoundSettings
{
	GENERATED_BODY()

		// --- Overall ---
		UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wind", meta = (ClampMin = "0", ClampMax = "1"))
		float Volume = 0.5f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wind") float SilentBelowKmh = 5.f;
	/** Speed where the wind reaches full level (it keeps growing a little beyond) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wind") float FullVolumeKmh = 150.f;
	/** <1 = audible already at low speed, >1 = only loud when fast */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wind") float LoudnessExponent = 0.9f;
	/** Smoothing of the airspeed input (s) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wind") float SpeedSmoothing = 0.2f;

	// --- Body (main rush, low-passed noise) ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wind|Body") float BodyGain = 1.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wind|Body") float BodyCutoffMin = 250.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wind|Body") float BodyCutoffMax = 2500.f;

	// --- Hiss (high band) ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wind|Hiss") float HissGain = 0.35f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wind|Hiss") float HissFrequencyMin = 1500.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wind|Hiss") float HissFrequencyMax = 7000.f;

	// --- Whistle (narrow tone, appears in gusts) ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wind|Whistle") float WhistleGain = 0.5f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wind|Whistle") float WhistleBaseFrequency = 300.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wind|Whistle") float WhistleFrequencyPerKmh = 8.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wind|Whistle") float WhistleQ = 30.f;

	// --- Rumble (low buffeting at high speed) ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wind|Rumble") float RumbleGain = 0.8f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wind|Rumble") float RumbleCutoff = 110.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wind|Rumble") float RumbleStartKmh = 60.f;

	// --- Canopy (used when SetAirspeed's bCanopyClosed is true) ---
	/** Perspex muffles the rush: low-pass cutoff inside the cockpit */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wind|Canopy") float CanopyCutoff = 700.f;
	/** Overall level drop of the airborne noise with the canopy closed */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wind|Canopy") float CanopyAttenuationDb = 12.f;
	/** Fraction of the hiss that leaks in (canopy seal / vents) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wind|Canopy", meta = (ClampMin = "0", ClampMax = "1"))
		float CanopyHissLeak = 0.1f;
	/** Fraction of the whistle that leaks in */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wind|Canopy", meta = (ClampMin = "0", ClampMax = "1"))
		float CanopyWhistleLeak = 0.3f;
	/** Low-frequency buffeting passes through the structure (1 = unchanged) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wind|Canopy") float CanopyRumbleGain = 1.f;
	/** Crossfade time when the canopy opens / closes (s) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wind|Canopy") float CanopyTransitionTime = 0.3f;

	// --- Gusts & stereo ---
	/** Loudness / brightness variation from gusts (0 = steady) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wind|Gusts") float GustAmount = 0.3f;
	/** >1 = faster, more turbulent gusts */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wind|Gusts") float GustSpeed = 1.f;
	/** 0 = mono, 1 = fully decorrelated left/right */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wind", meta = (ClampMin = "0", ClampMax = "1"))
		float StereoWidth = 0.7f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wind") bool bMuted = false;
};

/**
 * Procedural wind noise driven by airspeed.
 * Add to the pawn and call SetAirspeed every tick.
 */
UCLASS(ClassGroup = (Synth), meta = (BlueprintSpawnableComponent))
class COLAB_API UWindSynthComponent : public USynthComponent
{
	GENERATED_BODY()

public:
	UWindSynthComponent(const FObjectInitializer& ObjectInitializer);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wind")
		FWindSoundSettings Settings;

	/**
	 * Airspeed in km/h (indicated airspeed sounds most natural). Also applies changes made to Settings.
	 * @param bCanopyClosed  Sailplane cockpit: muffles and quiets the wind (crossfades smoothly when it changes).
	 */
	UFUNCTION(BlueprintCallable, Category = "Wind")
		void SetAirspeed(float AirspeedKmh, bool bCanopyClosed = false);

	UFUNCTION(BlueprintCallable, Category = "Wind")
		void SetWindMuted(bool bMuted);

protected:
	virtual bool Init(int32& SampleRate) override;
	virtual int32 OnGenerateAudio(float* OutAudio, int32 NumSamples) override;

private:
	/** Zavalishin TPT state-variable filter: stable at any cutoff, cheap per sample. */
	struct FSvf
	{
		float Ic1 = 0.f, Ic2 = 0.f, A1 = 0.f, A2 = 0.f, A3 = 0.f, K = 1.f;
		void Set(float Cutoff, float Q, float SampleRate);
		/** Returns lowpass; writes unity-peak bandpass to OutBand */
		float Tick(float X, float& OutBand);
	};

	/** Glides towards random targets at random intervals */
	struct FGust
	{
		float Value = 0.f, Target = 0.f, Left = 0.f, Duration = 1.f, MinTime = 1.f, MaxTime = 2.f;
	};

	void PushToAudioThread();
	float Random01();
	float RandomSigned() { return Random01() * 2.f - 1.f; }
	float StepGust(FGust& Gust, float Dt, float Speed);

	float GameAirspeed = 0.f;
	bool bGameCanopyClosed = false;

	// --- Audio-thread state ---
	FWindSoundSettings AudioSettings;
	float TargetSpeed = 0.f;
	float SmoothedSpeed = 0.f;
	float TargetCanopy = 0.f;
	float CanopyAmount = 0.f;   // 0 = open, 1 = closed (smoothed)
	FSvf Filters[2][4];         // [channel][body, hiss, whistle, rumble]
	FSvf CanopyFilter[2];
	FGust FastGust;
	FGust SlowGust;
	uint32 RngState = 0x9E3779B9u;
	int32 SampleRateHz = 48000;
};