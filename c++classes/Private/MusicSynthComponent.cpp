#include "MusicSynthComponent.h"
#include <cmath>

namespace MusicFM
{
	constexpr float TwoPi = 2.f * PI;

	// Minor-key progression i - VI - III - VII: (root offset in semitones, third: 3 = minor, 4 = major)
	constexpr int32 NumChords = 4;
	constexpr int32 ProgressionRoot[NumChords] = { 0, -4, 3, -2 };
	constexpr int32 ProgressionThird[NumChords] = { 3, 4, 4, 4 };
	constexpr int32 Scale[5] = { 0, 3, 5, 7, 10 }; // minor pentatonic

	// Internal levels (tuned in the demo); the user volumes multiply these
	constexpr float PadGain = 0.08f;
	constexpr float BassGain = 0.45f;
	constexpr float BassHarmonic = 0.3f;
	constexpr float SubGain = 0.4f;
	constexpr float PluckGain = 0.22f;
	constexpr float DrumGain = 0.55f;

	float MidiToFreq(int32 Note) { return 440.f * FMath::Pow(2.f, (Note - 69) / 12.f); }
}

UMusicSynthComponent::UMusicSynthComponent(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	PrimaryComponentTick.bCanEverTick = false;
	bAutoActivate = true;
	bAllowSpatialization = false; // music: plain stereo
}

// ---------------- Game thread API ----------------

void UMusicSynthComponent::SetIntensity(float NewIntensity)
{
	GameIntensity = FMath::Clamp(NewIntensity, 0.f, 1.f);
	PushToAudioThread();
}

void UMusicSynthComponent::SetInstrumentVolumes(float PadLevel, float BassLevel, float MelodyLevel, float DrumLevel)
{
	Settings.PadVolume = FMath::Clamp(PadLevel, 0.f, 2.f);
	Settings.BassVolume = FMath::Clamp(BassLevel, 0.f, 2.f);
	Settings.MelodyVolume = FMath::Clamp(MelodyLevel, 0.f, 2.f);
	Settings.DrumVolume = FMath::Clamp(DrumLevel, 0.f, 2.f);
	PushToAudioThread();
}

void UMusicSynthComponent::SetMasterVolume(float NewVolume)
{
	Settings.Volume = FMath::Clamp(NewVolume, 0.f, 1.f);
	PushToAudioThread();
}

float UMusicSynthComponent::IntensityFromTerrainClearance(float HeightAboveTerrainM, float EpicBelowM, float CalmAboveM)
{
	const float Range = FMath::Max(CalmAboveM - EpicBelowM, 1.f);
	const float T = FMath::Clamp((HeightAboveTerrainM - EpicBelowM) / Range, 0.f, 1.f);
	return 1.f - FMath::SmoothStep(0.f, 1.f, T);
}

void UMusicSynthComponent::PushToAudioThread()
{
	const FMusicSettings NewSettings = Settings;
	const float NewIntensity = GameIntensity;
	SynthCommand([this, NewSettings, NewIntensity]()
		{
			AudioSettings = NewSettings;
			TargetIntensity = NewIntensity;
		});
}

// ---------------- DSP helpers ----------------

void UMusicSynthComponent::FSvf::Set(float Cutoff, float Q, float SampleRate)
{
	Cutoff = FMath::Clamp(Cutoff, 10.f, SampleRate * 0.45f);
	const float G = FMath::Tan(PI * Cutoff / SampleRate);
	const float K = 1.f / FMath::Max(Q, 0.1f);
	A1 = 1.f / (1.f + G * (G + K));
	A2 = G * A1;
	A3 = G * A2;
}

float UMusicSynthComponent::FSvf::Lowpass(float X)
{
	const float V3 = X - Ic2;
	const float V1 = A1 * Ic1 + A2 * V3;
	const float V2 = Ic2 + A2 * Ic1 + A3 * V3;
	Ic1 = 2.f * V1 - Ic1;
	Ic2 = 2.f * V2 - Ic2;
	return V2;
}

float UMusicSynthComponent::FComb::Tick(float X, float Feedback, float Damp)
{
	const float Y = Buf[Index];
	Store = Y * (1.f - Damp) + Store * Damp;
	Buf[Index] = X + Store * Feedback;
	Index = (Index + 1) % Buf.Num();
	return Y;
}

float UMusicSynthComponent::FAllpass::Tick(float X)
{
	const float BufOut = Buf[Index];
	Buf[Index] = X + BufOut * 0.5f;
	Index = (Index + 1) % Buf.Num();
	return BufOut - X;
}

// ---------------- Setup ----------------

bool UMusicSynthComponent::Init(int32& SampleRate)
{
	NumChannels = 2;
	SampleRateHz = FMath::Max(SampleRate, 8000);
	AudioSettings = Settings;
	TargetIntensity = Intensity = GameIntensity;
	Rng.Initialize(Settings.Seed);

	// Freeverb-style reverb (sizes from 44.1 kHz, right channel slightly longer for width)
	const float Scale = SampleRateHz / 44100.f;
	const int32 CombSizes[4] = { 1116, 1188, 1277, 1356 };
	const int32 AllpassSizes[2] = { 556, 441 };
	for (int32 Ch = 0; Ch < 2; ++Ch)
	{
		const int32 Offset = Ch * 23;
		for (int32 i = 0; i < 4; ++i)
		{
			Combs[Ch][i].Buf.Init(0.f, FMath::Max(1, FMath::RoundToInt(CombSizes[i] * Scale) + Offset));
			Combs[Ch][i].Index = 0;
			Combs[Ch][i].Store = 0.f;
		}
		for (int32 i = 0; i < 2; ++i)
		{
			Allpasses[Ch][i].Buf.Init(0.f, FMath::Max(1, FMath::RoundToInt(AllpassSizes[i] * Scale) + Offset));
			Allpasses[Ch][i].Index = 0;
		}
	}

	DelayL.Reset();
	DelayR.Reset();
	EnsureDelay();

	for (FPluck& P : Plucks) { P = FPluck(); }
	for (FDrum& D : Drums) { D = FDrum(); }
	FMemory::Memzero(PadPhase, sizeof(PadPhase));
	BassPhase = SubPhase = 0.f;
	PulseSamples = 0;
	StepPhase = 0.0;
	Step = -1;
	TimeSeconds = 0.0;
	SetChord(0, true);
	return true;
}

void UMusicSynthComponent::EnsureDelay()
{
	// Dotted-eighth echo, follows the tempo
	const int32 Len = FMath::Max(1, FMath::RoundToInt(SampleRateHz * 0.75f * 60.f / FMath::Max(AudioSettings.Tempo, 20.f)));
	if (DelayL.Num() != Len)
	{
		DelayL.Init(0.f, Len);
		DelayR.Init(0.f, Len);
		DelayIndex = 0;
	}
}

// ---------------- Composition ----------------

void UMusicSynthComponent::ChordNotes(int32 Index, int32 OutNotes[4], int32& OutBass) const
{
	const int32 Root = AudioSettings.RootNote + MusicFM::ProgressionRoot[Index];
	const int32 Third = MusicFM::ProgressionThird[Index];
	OutNotes[0] = Root;
	OutNotes[1] = Root + 7;
	OutNotes[2] = Root + 12;
	OutNotes[3] = Root + 12 + Third;
	OutBass = Root - 12;
}

void UMusicSynthComponent::SetChord(int32 Index, bool bSnap)
{
	int32 Notes[4];
	int32 Bass;
	ChordNotes(Index, Notes, Bass);
	for (int32 i = 0; i < 4; ++i)
	{
		PadTarget[i] = MusicFM::MidiToFreq(Notes[i]);
		if (bSnap)
		{
			PadFreq[i] = PadTarget[i];
		}
	}
	BassTarget = MusicFM::MidiToFreq(Bass);
	if (bSnap)
	{
		BassFreq = BassTarget;
	}
	Chord = Index;
}

void UMusicSynthComponent::TriggerPluck(int32 Note, float Velocity)
{
	// Free voice, else steal the quietest
	FPluck* Voice = &Plucks[0];
	for (FPluck& P : Plucks)
	{
		if (!P.bOn) { Voice = &P; break; }
		if (P.Env < Voice->Env) { Voice = &P; }
	}
	Voice->bOn = true;
	Voice->Freq = MusicFM::MidiToFreq(Note);
	Voice->Phase = 0.f;
	Voice->Env = Velocity;
	Voice->Decay = FMath::Exp(-1.f / (SampleRateHz * (1.6f - 1.1f * Intensity))); // shorter notes when intense
	Voice->Pan = Rng.FRandRange(0.2f, 0.8f);
}

void UMusicSynthComponent::TriggerDrum(float Amp)
{
	FDrum* Voice = &Drums[0];
	for (FDrum& D : Drums)
	{
		if (!D.bOn) { Voice = &D; break; }
		if (D.Amp < Voice->Amp) { Voice = &D; }
	}
	Voice->bOn = true;
	Voice->T = 0;
	Voice->Phase = 0.f;
	Voice->Amp = Amp;
}

void UMusicSynthComponent::RunSequencer(int64 StepIndex)
{
	const int64 Bar = StepIndex / 16;
	const int32 S16 = static_cast<int32>(StepIndex % 16);
	const float I = Intensity;

	if (S16 == 0)
	{
		const int32 NewChord = static_cast<int32>((Bar / FMath::Max(AudioSettings.BarsPerChord, 1)) % MusicFM::NumChords);
		if (NewChord != Chord)
		{
			SetChord(NewChord, false);
		}
	}

	int32 Notes[4];
	int32 Bass;
	ChordNotes(Chord, Notes, Bass);

	// --- Melody: sparse pentatonic notes when calm, arpeggios when intense ---
	if (I < 0.6f)
	{
		if (S16 % 2 == 0 && Rng.FRand() < 0.06f + 0.45f * I)
		{
			int32 Note;
			if (Rng.FRand() < 0.6f)
			{
				Note = Notes[Rng.RandRange(1, 3)] + 12;
			}
			else
			{
				Note = AudioSettings.RootNote + 12 + MusicFM::Scale[Rng.RandRange(0, 4)] + 12 * Rng.RandRange(0, 1);
			}
			TriggerPluck(Note, Rng.FRandRange(0.5f, 0.9f));
		}
	}
	else
	{
		const bool bDense = I > 0.85f;
		if (bDense || S16 % 2 == 0)
		{
			static const int32 Pattern[8] = { 0, 1, 2, 3, 2, 1, 3, 2 };
			const int32 K = (bDense ? S16 : S16 / 2) % 8;
			const int32 Note = Notes[Pattern[K]] + 12 + (((S16 / 8) % 2) ? 12 : 0);
			TriggerPluck(Note, 0.55f + (K == 0 ? 0.3f : 0.f));
		}
	}

	// --- Drums: half notes, then a driving pattern ---
	if (I > 0.45f)
	{
		const float Amp = FMath::Min(1.f, (I - 0.45f) / 0.55f);
		float Accent = 0.f;
		if (I > 0.85f)
		{
			switch (S16) {
			case 0: Accent = 1.f; break; case 3: Accent = 0.5f; break; case 6: Accent = 0.7f; break;
			case 8: Accent = 0.9f; break; case 10: Accent = 0.5f; break; case 11: Accent = 0.6f; break; case 14: Accent = 0.7f; break; default: break;
			}
		}
		else if (I > 0.7f)
		{
			switch (S16) { case 0: Accent = 1.f; break; case 6: Accent = 0.6f; break; case 8: Accent = 0.9f; break; case 14: Accent = 0.6f; break; default: break; }
		}
		else
		{
			switch (S16) { case 0: Accent = 1.f; break; case 8: Accent = 0.8f; break; default: break; }
		}
		if (Accent > 0.f)
		{
			TriggerDrum(Amp * Accent);
		}
	}
}

// ---------------- Audio render ----------------

int32 UMusicSynthComponent::OnGenerateAudio(float* OutAudio, int32 NumSamples)
{
	using namespace MusicFM;
	const FMusicSettings& S = AudioSettings;
	EnsureDelay();

	const int32 NumFrames = NumSamples / 2;
	const float Fs = static_cast<float>(SampleRateHz);
	const float Dt = 1.f / Fs;
	const float Tempo = FMath::Max(S.Tempo, 20.f);
	const double StepSeconds = 60.0 / Tempo / 4.0;
	const double StepInc = 1.0 / (StepSeconds * Fs);

	const float PadGlide = 1.f - FMath::Exp(-Dt / 1.0f);
	const float BassGlide = 1.f - FMath::Exp(-Dt / 0.4f);
	const float PulseDecay = 0.15f;

	const float PadLevel = PadGain * S.PadVolume;
	const float BassLevel = BassGain * S.BassVolume;
	const float PluckLevel = PluckGain * S.MelodyVolume;
	const float DrumLevel = DrumGain * S.DrumVolume;

	for (int32 Frame = 0; Frame < NumFrames; ++Frame)
	{
		// --- Sequencer: one step per 16th note ---
		if (Step < 0 || StepPhase >= 1.0)
		{
			if (Step >= 0)
			{
				StepPhase -= 1.0;
			}
			++Step;

			Intensity += (TargetIntensity - Intensity) * (1.f - FMath::Exp(-static_cast<float>(StepSeconds) / FMath::Max(S.IntensitySmoothing, 0.01f)));
			RunSequencer(Step);
			if (Step % 2 == 0)
			{
				PulseSamples = 0; // bass pulse on every 8th
			}

			const float Cutoff = 600.f + 3400.f * FMath::Pow(Intensity, 1.5f) + 150.f * FMath::Sin(static_cast<float>(TimeSeconds) * TwoPi * 0.05f);
			PadFilter[0].Set(Cutoff, 0.9f, Fs);
			PadFilter[1].Set(Cutoff, 0.9f, Fs);
			OctaveMix = FMath::Max(0.f, (Intensity - 0.4f) / 0.6f);
			Grit = FMath::Clamp((Intensity - 0.5f) * 2.f, 0.f, 1.f);
		}

		// --- Pad: 4 chord notes x 2 detuned saws (+ octave layer when intense), gliding between chords ---
		float PadL = 0.f, PadR = 0.f;
		for (int32 i = 0; i < 4; ++i)
		{
			PadFreq[i] += (PadTarget[i] - PadFreq[i]) * PadGlide;
			float* Ph = PadPhase[i];
			float Sum = 0.f;
			Ph[0] = FMath::Fmod(Ph[0] + PadFreq[i] * 0.9965f * Dt, 1.f);
			Ph[1] = FMath::Fmod(Ph[1] + PadFreq[i] * 1.0035f * Dt, 1.f);
			Sum += (2.f * Ph[0] - 1.f) + (2.f * Ph[1] - 1.f);
			if (OctaveMix > 0.f)
			{
				Ph[2] = FMath::Fmod(Ph[2] + PadFreq[i] * 1.996f * Dt, 1.f);
				Ph[3] = FMath::Fmod(Ph[3] + PadFreq[i] * 2.004f * Dt, 1.f);
				Sum += ((2.f * Ph[2] - 1.f) + (2.f * Ph[3] - 1.f)) * OctaveMix * 0.6f;
			}
			if (i % 2) { PadL += Sum * 0.35f; PadR += Sum * 0.65f; }
			else { PadL += Sum * 0.65f; PadR += Sum * 0.35f; }
		}
		PadL = PadFilter[0].Lowpass(PadL) * PadLevel;
		PadR = PadFilter[1].Lowpass(PadR) * PadLevel;

		// --- Bass: sine + harmonic, grit + sub octave + 8th pulse fade in with intensity ---
		BassFreq += (BassTarget - BassFreq) * BassGlide;
		BassPhase = FMath::Fmod(BassPhase + BassFreq * Dt, 1.f);
		float Bass = FMath::Sin(TwoPi * BassPhase) + BassHarmonic * FMath::Sin(2.f * TwoPi * BassPhase);
		if (Grit > 0.f)
		{
			const float Drive = 1.f + 3.f * Grit;
			Bass = std::tanh(Bass * Drive) / std::tanh(Drive);
		}
		SubPhase = FMath::Fmod(SubPhase + BassFreq * 0.5f * Dt, 1.f);
		Bass += FMath::Sin(TwoPi * SubPhase) * SubGain * Grit;
		const float Pulse = 0.55f + 0.45f * FMath::Exp(-PulseSamples * Dt / PulseDecay);
		++PulseSamples;
		Bass *= BassLevel * (1.f + (Pulse - 1.f) * Grit);

		// --- Melody plucks ---
		float PluckL = 0.f, PluckR = 0.f;
		for (FPluck& P : Plucks)
		{
			if (!P.bOn)
			{
				continue;
			}
			P.Phase = FMath::Fmod(P.Phase + P.Freq * Dt, 1.f);
			const float Sample = (FMath::Sin(TwoPi * P.Phase) + 0.25f * FMath::Sin(2.f * TwoPi * P.Phase)) * P.Env;
			P.Env *= P.Decay;
			if (P.Env < 1e-4f)
			{
				P.bOn = false;
			}
			PluckL += Sample * (1.f - P.Pan);
			PluckR += Sample * P.Pan;
		}
		PluckL *= PluckLevel;
		PluckR *= PluckLevel;

		// Ping-pong echo on the melody
		const float EchoL = DelayL[DelayIndex];
		const float EchoR = DelayR[DelayIndex];
		DelayL[DelayIndex] = PluckL + EchoR * S.EchoFeedback;
		DelayR[DelayIndex] = PluckR + EchoL * S.EchoFeedback;
		DelayIndex = (DelayIndex + 1) % DelayL.Num();
		PluckL += EchoL * S.EchoMix;
		PluckR += EchoR * S.EchoMix;

		// --- Drums (timpani / taiko-like) ---
		float Drum = 0.f;
		for (FDrum& D : Drums)
		{
			if (!D.bOn)
			{
				continue;
			}
			const float T = D.T * Dt;
			const float Freq = 50.f + 70.f * FMath::Exp(-T / 0.04f);
			if (D.T > 0)
			{
				D.Phase = FMath::Fmod(D.Phase + Freq * Dt, 1.f);
			}
			const float Env = FMath::Exp(-T / 0.35f);
			Drum += (FMath::Sin(TwoPi * D.Phase) * Env + Rng.FRandRange(-1.f, 1.f) * 0.3f * FMath::Exp(-T / 0.01f)) * D.Amp;
			++D.T;
			if (Env < 1e-3f)
			{
				D.bOn = false;
			}
		}
		Drum *= DrumLevel;

		// --- Reverb ---
		const float ReverbIn = (PadL + PadR + PluckL + PluckR + Drum * 0.5f) * 0.03f;
		float Wet[2];
		for (int32 Ch = 0; Ch < 2; ++Ch)
		{
			float Acc = 0.f;
			for (int32 i = 0; i < 4; ++i)
			{
				Acc += Combs[Ch][i].Tick(ReverbIn, 0.84f, 0.3f);
			}
			for (int32 i = 0; i < 2; ++i)
			{
				Acc = Allpasses[Ch][i].Tick(Acc);
			}
			Wet[Ch] = Acc;
		}

		const float L = PadL + PluckL + Bass + Drum + Wet[0] * S.ReverbMix * 4.f;
		const float R = PadR + PluckR + Bass + Drum + Wet[1] * S.ReverbMix * 4.f;
		const float Master = FMath::Clamp(S.Volume, 0.f, 1.f);
		OutAudio[Frame * 2] = std::tanh(L) * Master;
		OutAudio[Frame * 2 + 1] = std::tanh(R) * Master;

		StepPhase += StepInc;
		TimeSeconds += Dt;
	}

	return NumSamples;
}