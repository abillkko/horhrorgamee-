#include "HorrorPlayerState.h"

#include "HorrorGameInstance.h"
#include "HorrorPlayerController.h"
#include "Components/AudioComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundAttenuation.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Interfaces/VoiceCapture.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Net/UnrealNetwork.h"
#include "Sound/SoundWaveProcedural.h"
#include "TimerManager.h"
#include "VoiceModule.h"

DEFINE_LOG_CATEGORY_STATIC(LogVoiceMimic, Log, All);

namespace
{
	constexpr float ChatRadius = 2700.f;
	constexpr int32 MicSampleRate = 16000;          // пишем 16 кГц, храним 8 кГц
	constexpr int32 FrameSamples = MicSampleRate / 50; // кадр 20 мс
	constexpr int32 ChunkBytes = 4096;
	constexpr int32 MaxClips = 8;
	constexpr float MinSpeechSeconds = 0.5f;
	constexpr float MaxClipSeconds = 3.5f;
	constexpr float PauseToEndPhrase = 0.4f;
	constexpr float ClipCooldown = 6.f;

	uint8 LinearToMuLaw(int16 Sample)
	{
		constexpr int32 Bias = 0x84;
		constexpr int32 Clip = 32635;
		int32 S = Sample;
		const int32 Sign = (S >> 8) & 0x80;
		if (Sign)
		{
			S = -S;
		}
		S = FMath::Min(S, Clip) + Bias;
		int32 Exponent = 7;
		for (int32 Mask = 0x4000; (S & Mask) == 0 && Exponent > 0; Mask >>= 1)
		{
			--Exponent;
		}
		const int32 Mantissa = (S >> (Exponent + 3)) & 0x0F;
		return static_cast<uint8>(~(Sign | (Exponent << 4) | Mantissa));
	}

	int16 MuLawToLinear(uint8 Value)
	{
		const int32 U = ~Value & 0xFF;
		const int32 Exponent = (U >> 4) & 0x07;
		const int32 Mantissa = U & 0x0F;
		const int32 S = (((Mantissa << 3) + 0x84) << Exponent) - 0x84;
		return static_cast<int16>((U & 0x80) ? -S : S);
	}
}

float FVoiceClip::GetDuration() const
{
	return Data.Num() / static_cast<float>(AHorrorPlayerState::VoiceSampleRate);
}

AHorrorPlayerState::AHorrorPlayerState()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickInterval = 0.04f;
}

void AHorrorPlayerState::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AHorrorPlayerState, ColorIndex);
	DOREPLIFETIME(AHorrorPlayerState, bTaken);
	DOREPLIFETIME(AHorrorPlayerState, bMonster);
}

void AHorrorPlayerState::BeginPlay()
{
	Super::BeginPlay();
}

void AHorrorPlayerState::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	StopCapture();
	StopPlayback();
	Super::EndPlay(EndPlayReason);
}

void AHorrorPlayerState::SetTaken()
{
	bTaken = true;
	OnRep_Taken(); // на listen-сервере OnRep сам не вызывается
}

void AHorrorPlayerState::OnRep_Taken()
{
	if (bTaken)
	{
		StopCapture();
		StopPlayback();
		GetWorldTimerManager().ClearTimer(FakeVoiceTimer);
	}
}

FLinearColor AHorrorPlayerState::GetParkaColor(int32 Index)
{
	static const FLinearColor Colors[] = {
		FLinearColor(0.75f, 0.12f, 0.08f), // красная
		FLinearColor(0.12f, 0.28f, 0.75f), // синяя
		FLinearColor(0.85f, 0.62f, 0.08f), // жёлтая
		FLinearColor(0.15f, 0.55f, 0.22f), // зелёная
	};
	return Colors[((Index % 4) + 4) % 4];
}

// ---------------------------------------------------------------- запись фраз

bool AHorrorPlayerState::IsLocalPlayerState() const
{
	const APlayerController* PC = Cast<APlayerController>(GetOwner());
	return PC && PC->IsLocalController();
}

void AHorrorPlayerState::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (Speaker && (bTaken || bMonster || !GetPawn() || GetWorld()->GetTimeSeconds() - LastPacket > .45f))
	{
		StopPlayback();
	}
	if (!IsLocalPlayerState() || UHorrorGameInstance::IsMenuWorld(GetWorld()) || bTaken || bMonster)
	{
		if (Capture.IsValid()) StopCapture();
		return;
	}
	if (!bCaptureTried)
	{
		bCaptureTried = true;
		bTestVoice = FParse::Param(FCommandLine::Get(), TEXT("FakeVoice"));
		if (bTestVoice)
		{
			GetWorldTimerManager().SetTimer(FakeVoiceTimer, this, &AHorrorPlayerState::SendFakeClip, 7.f, true, 2.f);
		}
	}
	if (bTestVoice)
	{
		const int32 End = FMath::Min(TestSamples.Num(), TestPosition + 2 * FrameSamples);
		while (TestPosition + FrameSamples <= End)
		{
			ProcessFrame(TestSamples.GetData() + TestPosition, FrameSamples);
			TestPosition += FrameSamples;
		}
		return;
	}
	ReadMicrophone(DeltaSeconds);
}

bool AHorrorPlayerState::Speaking() const
{
	return GetWorld()->GetTimeSeconds() < VoiceUntil;
}

void AHorrorPlayerState::ToggleMic()
{
	if (bTaken || bTestVoice || UHorrorGameInstance::IsMenuWorld(GetWorld())) return;
	if (Capture.IsValid())
	{
		StopCapture();
		return;
	}
	StartCapture();
	bMicFailed = !Capture.IsValid();
}

void AHorrorPlayerState::StopCapture()
{
	if (Capture.IsValid())
	{
		Capture->Stop();
		Capture->Shutdown();
		Capture.Reset();
	}
	VoiceUntil = -1.f;
	Carry.Reset();
	Packet.Reset();
	Segment.Reset();
	SpeechFrames = 0;
	SilenceTime = 0.f;
}

void AHorrorPlayerState::ToggleEcho()
{
	bEcho = !bEcho;
	Segment.Reset();
	SpeechFrames = 0;
	SilenceTime = 0.f;
	if (!bEcho)
	{
		Clips.Reset();
		Pending.Reset();
		ServerClearEcho();
	}
}

void AHorrorPlayerState::ServerClearEcho_Implementation()
{
	MulticastClearEcho();
}

void AHorrorPlayerState::MulticastClearEcho_Implementation()
{
	Clips.Reset();
	Pending.Reset();
}

void AHorrorPlayerState::StreamFrame(const int16* Samples, int32 Num, bool bSpeech)
{
	if (bSpeech) VoiceUntil = GetWorld()->GetTimeSeconds() + .24f;
	if (!Speaking() || GetNetMode() == NM_Standalone)
	{
		Packet.Reset();
		return;
	}
	for (int32 i = 0; i < Num; ++i) Packet.Add(LinearToMuLaw(Samples[i]));
	if (Packet.Num() >= 2 * FrameSamples)
	{
		ServerSpeech(Packet);
		Packet.Reset();
	}
}

void AHorrorPlayerState::ServerSpeech_Implementation(const TArray<uint8>& Data)
{
	const APawn* Source = GetPawn();
	if (!Source || bTaken || Data.Num() != 2 * FrameSamples) return;
	const float Now = GetWorld()->GetTimeSeconds();
	PacketBudget = FMath::Min(3200.f, PacketBudget + (Now - LastBudgetTime) * 17000.f);
	LastBudgetTime = Now;
	if (PacketBudget < Data.Num()) return;
	PacketBudget -= Data.Num();
	for (auto It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		AHorrorPlayerController* PC = Cast<AHorrorPlayerController>(It->Get());
		if (!PC || PC == GetOwner() || !PC->GetViewTarget()) continue;
		if (Source->GetDistanceTo(PC->GetViewTarget()) < ChatRadius)
		{
			PC->ClientSpeech(this, Data);
		}
	}
}

void AHorrorPlayerState::StopPlayback()
{
	if (IsValid(Speaker)) Speaker->Stop();
	Speaker = nullptr;
	Stream = nullptr;
}

void AHorrorPlayerState::PlayPacket(const TArray<uint8>& Data)
{
	APawn* Pawn = GetPawn();
	if (!Pawn || bTaken || IsLocalPlayerState() || Data.Num() != 2 * FrameSamples) return;
	LastPacket = GetWorld()->GetTimeSeconds();
	if (!IsValid(Speaker) || !Speaker->IsPlaying())
	{
		StopPlayback();
		Stream = NewObject<USoundWaveProcedural>(this);
		Stream->SetSampleRate(MicSampleRate);
		Stream->NumChannels = 1;
		Stream->Duration = INDEFINITELY_LOOPING_DURATION;
		Stream->SoundGroup = SOUNDGROUP_Voice;
		USoundAttenuation* Att = NewObject<USoundAttenuation>(this);
		Att->Attenuation.bAttenuate = true;
		Att->Attenuation.bSpatialize = true;
		Att->Attenuation.AttenuationShapeExtents = FVector(400.f, 0.f, 0.f);
		Att->Attenuation.FalloffDistance = ChatRadius - 400.f;
		uint8 Silence[2 * FrameSamples] = {};
		Stream->QueueAudio(Silence, sizeof(Silence));
		Speaker = UGameplayStatics::SpawnSoundAttached(Stream, Pawn->GetRootComponent(), NAME_None,
			FVector(0,0,64), EAttachLocation::KeepRelativeOffset, true, 1.f, 1.f, 0.f, Att);
		if (!Speaker) return;
		UE_LOG(LogVoiceMimic, Display, TEXT("Proximity stream started for player %d"), GetPlayerId());
	}
	if (Stream->GetAvailableAudioByteCount() > MicSampleRate / 2) Stream->ResetAudio();
	int16 Pcm[2 * FrameSamples];
	for (int32 i = 0; i < Data.Num(); ++i) Pcm[i] = MuLawToLinear(Data[i]);
	Stream->QueueAudio(reinterpret_cast<const uint8*>(Pcm), sizeof(Pcm));
	++ReceivedPackets;
}

void AHorrorPlayerState::StartCapture()
{
	if (!FVoiceModule::Get().IsVoiceEnabled())
	{
		UE_LOG(LogVoiceMimic, Display, TEXT("Voice is disabled, no phrase recording"));
		return;
	}
	Capture = FVoiceModule::Get().CreateVoiceCapture(FString(), MicSampleRate, 1);
	if (!Capture.IsValid() || !Capture->Start())
	{
		UE_LOG(LogVoiceMimic, Display, TEXT("No microphone, phrase recording is off"));
		Capture.Reset();
		return;
	}
	UE_LOG(LogVoiceMimic, Display, TEXT("Microphone ready"));
}

void AHorrorPlayerState::ReadMicrophone(float DeltaSeconds)
{
	if (!Capture.IsValid())
	{
		return;
	}
	uint32 Available = 0;
	const EVoiceCaptureState::Type CaptureState = Capture->GetCaptureState(Available);
	if (CaptureState != EVoiceCaptureState::Ok || Available < 2)
	{
		// Тишина (микрофон может вообще не присылать данные) — фраза закончилась
		if (Segment.Num() > 0)
		{
			SilenceTime += DeltaSeconds;
			if (SilenceTime > PauseToEndPhrase)
			{
				FinishSegment();
			}
		}
		return;
	}
	TArray<uint8> Buffer;
	Buffer.SetNumUninitialized(Available);
	uint32 Read = 0;
	Capture->GetVoiceData(Buffer.GetData(), Available, Read);
	if (bTaken)
	{
		return; // забранный больше не «кормит» скинволкера
	}
	Carry.Append(reinterpret_cast<const int16*>(Buffer.GetData()), Read / 2);
	int32 Pos = 0;
	while (Carry.Num() - Pos >= FrameSamples)
	{
		ProcessFrame(Carry.GetData() + Pos, FrameSamples);
		Pos += FrameSamples;
	}
	Carry.RemoveAt(0, Pos);
}

void AHorrorPlayerState::ProcessFrame(const int16* Samples, int32 Num)
{
	double Sum = 0.0;
	for (int32 i = 0; i < Num; ++i)
	{
		Sum += static_cast<double>(Samples[i]) * Samples[i];
	}
	const float Rms = FMath::Sqrt(static_cast<float>(Sum / Num));
	const bool bSpeech = Rms > FMath::Max(500.f, NoiseFloor * 3.f);
	if (!bSpeech)
	{
		NoiseFloor = FMath::Lerp(NoiseFloor, Rms, 0.05f);
	}
	StreamFrame(Samples, Num, bSpeech);
	if (!bEcho) return;
	if (!bSpeech && Segment.Num() == 0)
	{
		return;
	}
	// 16 → 8 кГц: среднее пар отсчётов
	for (int32 i = 0; i + 1 < Num; i += 2)
	{
		Segment.Add(static_cast<int16>((static_cast<int32>(Samples[i]) + Samples[i + 1]) / 2));
	}
	if (bSpeech)
	{
		SilenceTime = 0.f;
		++SpeechFrames;
	}
	else
	{
		SilenceTime += Num / static_cast<float>(MicSampleRate);
	}
	if (SilenceTime > PauseToEndPhrase || Segment.Num() >= VoiceSampleRate * MaxClipSeconds)
	{
		FinishSegment();
	}
}

void AHorrorPlayerState::FinishSegment()
{
	const float Now = GetWorld()->GetTimeSeconds();
	const bool bLongEnough = SpeechFrames * 0.02f >= MinSpeechSeconds;
	if (bLongEnough && Now >= NextClipTime)
	{
		// Хвост тишины не нужен
		const int32 Trim = FMath::Min(Segment.Num(), FMath::RoundToInt(SilenceTime * VoiceSampleRate));
		Segment.SetNum(Segment.Num() - Trim);
		NextClipTime = Now + ClipCooldown;
		SubmitClip(Segment);
	}
	Segment.Reset();
	SpeechFrames = 0;
	SilenceTime = 0.f;
}

void AHorrorPlayerState::SendFakeClip()
{
	if (++FakeClipsSent > 3)
	{
		GetWorldTimerManager().ClearTimer(FakeVoiceTimer);
		return;
	}
	// Похожий на голос гул: основной тон с гармониками, «слоги» по 4 в секунду
	const int32 Num = FMath::RoundToInt(VoiceSampleRate * 1.3f);
	TArray<int16> Samples;
	Samples.SetNumUninitialized(Num);
	double Phase = 0.0;
	for (int32 i = 0; i < Num; ++i)
	{
		const float T = i / static_cast<float>(VoiceSampleRate);
		const float F0 = 120.f + 25.f * FakeClipsSent + 18.f * FMath::Sin(2.f * PI * 1.5f * T);
		Phase += 2.0 * PI * F0 / VoiceSampleRate;
		float V = 0.f;
		for (int32 H = 1; H <= 14; ++H)
		{
			const float Hz = H * F0;
			const float Gain = FMath::Exp(-FMath::Square((Hz - 700.f) / 250.f))
				+ 0.6f * FMath::Exp(-FMath::Square((Hz - 1200.f) / 300.f)) + 0.12f;
			V += Gain * FMath::Sin(static_cast<float>(H * Phase));
		}
		const float Envelope = FMath::Pow(FMath::Abs(FMath::Sin(PI * T * 4.f)), 0.6f)
			* FMath::Min(1.f, FMath::Min(T, 1.3f - T) * 10.f);
		Samples[i] = static_cast<int16>(FMath::Clamp(V * Envelope * 4500.f, -32000.f, 32000.f));
	}
	// Synthetic speech exercises both the live stream and the phrase detector.
	TestSamples.Reset();
	TestPosition = 0;
	for (const int16 S : Samples)
	{
		TestSamples.Add(S);
		TestSamples.Add(S);
	}
	TestSamples.AddZeroed(MicSampleRate / 2);
}

void AHorrorPlayerState::SubmitClip(const TArray<int16>& Samples)
{
	if (Samples.Num() == 0)
	{
		return;
	}
	TArray<uint8> Data;
	Data.SetNumUninitialized(Samples.Num());
	for (int32 i = 0; i < Samples.Num(); ++i)
	{
		Data[i] = LinearToMuLaw(Samples[i]);
	}
	const int32 Id = NextClipId++;
	const int32 Count = FMath::DivideAndRoundUp(Data.Num(), ChunkBytes);
	for (int32 Index = 0; Index < Count; ++Index)
	{
		const int32 Start = Index * ChunkBytes;
		TArray<uint8> Chunk(Data.GetData() + Start, FMath::Min(ChunkBytes, Data.Num() - Start));
		if (HasAuthority())
		{
			MulticastVoiceChunk(Id, Index, Count, Chunk); // хост: сразу всем
		}
		else
		{
			ServerVoiceChunk(Id, Index, Count, Chunk);
		}
	}
	StoreClip(Id, MoveTemp(Data));
}

void AHorrorPlayerState::ServerVoiceChunk_Implementation(int32 ClipId, int32 Index, int32 Count, const TArray<uint8>& Data)
{
	if (bTaken || Count <= 0 || Count > 7 || Index < 0 || Index >= Count || Data.Num() == 0 || Data.Num() > ChunkBytes)
	{
		return;
	}
	MulticastVoiceChunk(ClipId, Index, Count, Data); // раздать всем, сервер соберёт себе там же
}

void AHorrorPlayerState::MulticastVoiceChunk_Implementation(int32 ClipId, int32 Index, int32 Count, const TArray<uint8>& Data)
{
	if (IsLocalPlayerState() && (!bEcho || FindClip(ClipId)))
	{
		return; // своя фраза уже есть
	}
	ReceiveChunk(ClipId, Index, Count, Data);
}

void AHorrorPlayerState::ReceiveChunk(int32 ClipId, int32 Index, int32 Count, const TArray<uint8>& Data)
{
	if (FindClip(ClipId) || Count <= 0 || Count > 16 || Index < 0 || Index >= Count)
	{
		return;
	}
	if (Pending.Num() >= 3 && !Pending.Contains(ClipId)) Pending.Reset();
	TArray<TArray<uint8>>& Parts = Pending.FindOrAdd(ClipId);
	Parts.SetNum(Count);
	Parts[Index] = Data;
	for (const TArray<uint8>& Part : Parts)
	{
		if (Part.Num() == 0)
		{
			return; // ещё не всё пришло
		}
	}
	TArray<uint8> Full;
	for (const TArray<uint8>& Part : Parts)
	{
		Full.Append(Part);
	}
	Pending.Remove(ClipId);
	StoreClip(ClipId, MoveTemp(Full));
}

void AHorrorPlayerState::StoreClip(int32 Id, TArray<uint8>&& Data)
{
	if (FindClip(Id))
	{
		return;
	}
	FVoiceClip& Clip = Clips.AddDefaulted_GetRef();
	Clip.Id = Id;
	Clip.Data = MoveTemp(Data);
	UE_LOG(LogVoiceMimic, Display, TEXT("Voice clip %d of %s stored (%.1fs)"), Id, *GetPlayerName(), Clip.GetDuration());
	if (Clips.Num() > MaxClips)
	{
		Clips.RemoveAt(0);
	}
}

const FVoiceClip* AHorrorPlayerState::FindClip(int32 Id) const
{
	return Clips.FindByPredicate([Id](const FVoiceClip& C) { return C.Id == Id; });
}

int32 AHorrorPlayerState::GetRandomClipId() const
{
	return Clips.Num() > 0 ? Clips[FMath::RandRange(0, Clips.Num() - 1)].Id : INDEX_NONE;
}

USoundWave* AHorrorPlayerState::MakeSound(UObject* Outer, const FVoiceClip& Clip)
{
	USoundWaveProcedural* Wave = NewObject<USoundWaveProcedural>(Outer);
	Wave->SetSampleRate(VoiceSampleRate);
	Wave->NumChannels = 1;
	Wave->Duration = Clip.GetDuration();
	Wave->SoundGroup = SOUNDGROUP_Voice;
	Wave->bLooping = false;
	TArray<int16> Pcm;
	Pcm.SetNumUninitialized(Clip.Data.Num());
	for (int32 i = 0; i < Clip.Data.Num(); ++i)
	{
		Pcm[i] = MuLawToLinear(Clip.Data[i]);
	}
	Wave->QueueAudio(reinterpret_cast<const uint8*>(Pcm.GetData()), Pcm.Num() * sizeof(int16));
	return Wave;
}
