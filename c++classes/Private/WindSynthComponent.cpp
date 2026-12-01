#include "WindSynthComponent.h"
#include <cmath>

UWindSynthComponent::UWindSynthComponent(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	PrimaryComponentTick.bCanEverTick = false;
	bAutoActivate = true;
	bAllowSpatialization = false; // the wind is around the pilot's head: plain stereo
}

bool UWindSynthComponent::Init(int32& SampleRate)
{
	NumChannels = 2;
	SampleRateHz = FMath::Max(SampleRate, 8000);
	AudioSettings = Settings;
	TargetCanopy = CanopyAmount = bGameCanopyClosed ? 1.f : 0.f; // no fade at spawn
	FastGust.MinTime = 0.4f;
	FastGust.MaxTime = 1.5f;
	SlowGust.MinTime = 1.5f;
	SlowGust.MaxTime = 4.f;
	return true;
}

void UWindSynthComponent::SetAirspeed(float AirspeedKmh, bool bCanopyClosed)
{
	GameAirspeed = AirspeedKmh;
	bGameCanopyClosed = bCanopyClosed;
	PushToAudioThread();
}

void UWindSynthComponent::SetWindMuted(bool bMuted)
{
	Settings.bMuted = bMuted;
	PushToAudioThread();
}

void UWindSynthComponent::PushToAudioThread()
{
	const FWindSoundSettings NewSettings = Settings;
	const float NewSpeed = FMath::Max(GameAirspeed, 0.f);
	const float NewCanopy = bGameCanopyClosed ? 1.f : 0.f;
	SynthCommand([this, NewSettings, NewSpeed, NewCanopy]()
		{
			AudioSettings = NewSettings;
			TargetSpeed = NewSpeed;
			TargetCanopy = NewCanopy;
		});
}

float UWindSynthComponent::Random01()
{
	// xorshift32: fast, good enough for audio noise
	RngState ^= RngState << 13;
	RngState ^= RngState >> 17;
	RngState ^= RngState << 5;
	return (RngState & 0x00FFFFFF) / 16777216.f;
}

float UWindSynthComponent::StepGust(FGust& Gust, float Dt, float Speed)
{
	Gust.Left -= Dt * Speed;
	if (Gust.Left <= 0.f)
	{
		Gust.Target = RandomSigned();
		Gust.Duration = FMath::Lerp(Gust.MinTime, Gust.MaxTime, Random01());
		Gust.Left = Gust.Duration;
	}
	Gust.Value += (Gust.Target - Gust.Value) * (1.f - FMath::Exp(-Dt * Speed / (0.5f * Gust.Duration)));
	return Gust.Value;
}

void UWindSynthComponent::FSvf::Set(float Cutoff, float Q, float SampleRate)
{
	Cutoff = FMath::Clamp(Cutoff, 10.f, SampleRate * 0.45f);
	const float G = FMath::Tan(PI * Cutoff / SampleRate);
	K = 1.f / FMath::Max(Q, 0.1f);
	A1 = 1.f / (1.f + G * (G + K));
	A2 = G * A1;
	A3 = G * A2;
}

float UWindSynthComponent::FSvf::Tick(float X, float& OutBand)
{
	const float V3 = X - Ic2;
	const float V1 = A1 * Ic1 + A2 * V3;
	const float V2 = Ic2 + A2 * Ic1 + A3 * V3;
	Ic1 = 2.f * V1 - Ic1;
	Ic2 = 2.f * V2 - Ic2;
	OutBand = V1 * K; // unity gain at the centre frequency
	return V2;
}

int32 UWindSynthComponent::OnGenerateAudio(float* OutAudio, int32 NumSamples)
{
	const FWindSoundSettings& S = AudioSettings;
	const int32 NumFrames = NumSamples / 2; // interleaved stereo
	const float BlockTime = NumFrames / static_cast<float>(SampleRateHz);

	// --- Per-block parameters ---
	SmoothedSpeed += (TargetSpeed - SmoothedSpeed) * (1.f - FMath::Exp(-BlockTime / FMath::Max(S.SpeedSmoothing, 0.001f)));
	CanopyAmount += (TargetCanopy - CanopyAmount) * (1.f - FMath::Exp(-BlockTime / FMath::Max(S.CanopyTransitionTime, 0.001f)));

	const float V = SmoothedSpeed;
	const float Range = FMath::Max(S.FullVolumeKmh - S.SilentBelowKmh, 1.f);
	const float Level = FMath::Clamp((V - S.SilentBelowKmh) / Range, 0.f, 1.3f);
	const float LevelClamped = FMath::Min(Level, 1.f);

	const float GustSpeed = FMath::Max(S.GustSpeed, 0.01f);
	const float Gust = 0.4f * StepGust(FastGust, BlockTime, GustSpeed) + 0.6f * StepGust(SlowGust, BlockTime, GustSpeed);
	const float GustMul = 1.f + S.GustAmount * Gust * FMath::Min(1.f, 2.f * Level);

	const float Loudness = FMath::Pow(Level, FMath::Max(S.LoudnessExponent, 0.1f)) * GustMul;
	const float BodyCutoff = (S.BodyCutoffMin + (S.BodyCutoffMax - S.BodyCutoffMin) * FMath::Pow(LevelClamped, 0.8f))
		* (1.f + 0.25f * S.GustAmount * Gust);
	const float HissFreq = FMath::Lerp(S.HissFrequencyMin, S.HissFrequencyMax, LevelClamped);
	const float WhistleFreq = S.WhistleBaseFrequency + V * S.WhistleFrequencyPerKmh;
	const float RumbleLevel = FMath::Clamp((V - S.RumbleStartKmh) / FMath::Max(S.FullVolumeKmh - S.RumbleStartKmh, 1.f), 0.f, 1.3f);

	const float MasterGain = S.bMuted ? 0.f : 1.f;
	const float GainBody = S.BodyGain * Loudness * MasterGain;
	const float GainHiss = S.HissGain * Level * Level * GustMul * MasterGain;
	const float GainWhistle = S.WhistleGain * Level * FMath::Max(0.f, Gust) * MasterGain;
	const float GainRumble = S.RumbleGain * RumbleLevel * RumbleLevel * GustMul * MasterGain;

	// Canopy: crossfade between open sound and muffled + attenuated sound; rumble passes through the structure
	const float Closed = CanopyAmount;
	const float Open = 1.f - Closed;
	const float CanopyGain = FMath::Pow(10.f, -FMath::Max(S.CanopyAttenuationDb, 0.f) / 20.f);
	const float HissLeak = FMath::Clamp(S.CanopyHissLeak, 0.f, 1.f);
	const float WhistleLeak = FMath::Clamp(S.CanopyWhistleLeak, 0.f, 1.f);
	const float RumbleMix = Open + S.CanopyRumbleGain * Closed;

	const float Fs = static_cast<float>(SampleRateHz);
	for (int32 Ch = 0; Ch < 2; ++Ch)
	{
		Filters[Ch][0].Set(BodyCutoff, 0.7f, Fs);
		Filters[Ch][1].Set(HissFreq, 0.8f, Fs);
		Filters[Ch][2].Set(WhistleFreq, S.WhistleQ, Fs);
		Filters[Ch][3].Set(S.RumbleCutoff, 0.7f, Fs);
		CanopyFilter[Ch].Set(S.CanopyCutoff, 0.6f, Fs);
	}

	const float Width = FMath::Clamp(S.StereoWidth, 0.f, 1.f);
	const float Drive = FMath::Clamp(S.Volume, 0.f, 1.f) * 2.f;

	// --- Per-sample: shared + per-channel noise -> 4 filters -> canopy -> soft clip ---
	for (int32 Frame = 0; Frame < NumFrames; ++Frame)
	{
		const float Common = RandomSigned();
		for (int32 Ch = 0; Ch < 2; ++Ch)
		{
			const float X = Common * (1.f - Width) + RandomSigned() * Width;
			float Unused;
			const float Body = Filters[Ch][0].Tick(X, Unused) * GainBody;
			float Hiss;
			Filters[Ch][1].Tick(X, Hiss);
			Hiss *= GainHiss;
			float Whistle;
			Filters[Ch][2].Tick(X, Whistle);
			Whistle *= GainWhistle;
			const float Rumble = Filters[Ch][3].Tick(X, Unused) * GainRumble;

			const float AirborneOpen = Body + Hiss + Whistle;
			// Canopy filter always runs so its state is ready when the canopy closes (no click)
			const float Muffled = CanopyFilter[Ch].Tick(Body + Hiss * HissLeak + Whistle * WhistleLeak, Unused);
			const float Airborne = AirborneOpen * Open + Muffled * CanopyGain * Closed;

			const float Y = Airborne + Rumble * RumbleMix;
			OutAudio[Frame * 2 + Ch] = std::tanh(Y * Drive) * 0.5f;
		}
	}

	return NumSamples;
}