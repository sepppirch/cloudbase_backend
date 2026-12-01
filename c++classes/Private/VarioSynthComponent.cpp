#include "VarioSynthComponent.h"

UVarioSynthComponent::UVarioSynthComponent(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	PrimaryComponentTick.bCanEverTick = false;
	bAutoActivate = true;               // starts playing when the pawn spawns
	bAllowSpatialization = false;       // cockpit instrument: plain 2D sound
}

bool UVarioSynthComponent::Init(int32& SampleRate)
{
	NumChannels = 1;
	SampleRateHz = FMath::Max(SampleRate, 8000);
	AudioSettings = Settings;
	Frequency = Settings.ClimbBaseFrequency;
	return true;
}

void UVarioSynthComponent::SetClimbRate(float ClimbRateMs)
{
	GameClimbRate = ClimbRateMs;
	PushToAudioThread();
}

void UVarioSynthComponent::SetVarioMuted(bool bMuted)
{
	Settings.bMuted = bMuted;
	PushToAudioThread();
}

void UVarioSynthComponent::PushToAudioThread()
{
	// Copy everything the audio thread needs; the lambda runs on the audio render thread
	const FVarioSoundSettings NewSettings = Settings;
	const float NewClimb = GameClimbRate;
	SynthCommand([this, NewSettings, NewClimb]()
		{
			AudioSettings = NewSettings;
			TargetClimb = NewClimb;
		});
}

int32 UVarioSynthComponent::OnGenerateAudio(float* OutAudio, int32 NumSamples)
{
	const FVarioSoundSettings& S = AudioSettings;
	const float Dt = 1.f / SampleRateHz;

	// Vario damping (per block)
	const float BlockTime = NumSamples * Dt;
	SmoothedClimb += (TargetClimb - SmoothedClimb) * (1.f - FMath::Exp(-BlockTime / FMath::Max(S.Damping, 0.001f)));
	const float Climb = SmoothedClimb;

	const bool bClimbing = !S.bMuted && Climb >= S.LiftThreshold;
	const bool bSinking = !S.bMuted && S.bSinkAlarm && Climb <= S.SinkThreshold;

	float TargetFrequency = Frequency;
	float BeepRate = 0.f;
	if (bClimbing)
	{
		const float Above = Climb - S.LiftThreshold;
		TargetFrequency = FMath::Min(S.ClimbBaseFrequency + Above * S.ClimbFrequencyPerMs, S.MaxFrequency);
		BeepRate = FMath::Min(S.BeepRateAtThreshold + Above * S.BeepRatePerMs, S.MaxBeepRate);
		if (!bWasClimbing)
		{
			BeepPhase = 0.f; // first beep starts immediately when entering lift
		}
	}
	else if (bSinking)
	{
		TargetFrequency = FMath::Max(S.SinkBaseFrequency + (Climb - S.SinkThreshold) * S.SinkFrequencyPerMs, S.MinFrequency);
	}
	bWasClimbing = bClimbing;

	// Smooth pitch changes (20 ms) and click-free beep edges (4 ms)
	const float GlideCoef = 1.f - FMath::Exp(-Dt / 0.02f);
	const float EnvCoef = 1.f - FMath::Exp(-Dt / 0.004f);
	const float Duty = FMath::Clamp(S.BeepDutyCycle, 0.05f, 0.95f);
	const float Volume = FMath::Clamp(S.Volume, 0.f, 1.f);

	for (int32 i = 0; i < NumSamples; ++i)
	{
		Frequency += (TargetFrequency - Frequency) * GlideCoef;
		Phase += 2.f * PI * Frequency * Dt;
		if (Phase > 2.f * PI)
		{
			Phase -= 2.f * PI;
		}

		float Gate = 0.f;
		if (bClimbing)
		{
			BeepPhase += BeepRate * Dt;
			if (BeepPhase >= 1.f)
			{
				BeepPhase -= 1.f;
			}
			Gate = BeepPhase < Duty ? 1.f : 0.f;
		}
		else if (bSinking)
		{
			Gate = 1.f;
		}

		Envelope += (Gate - Envelope) * EnvCoef;
		OutAudio[i] = FMath::Sin(Phase) * Envelope * Volume;
	}

	return NumSamples;
}