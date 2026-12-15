#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerState.h"
#include "HorrorPlayerState.generated.h"

class IVoiceCapture;
class USoundWave;

/** Записанная фраза игрока: 8 кГц, моно, μ-law (1 байт на отсчёт). */
struct FVoiceClip
{
	int32 Id = 0;
	TArray<uint8> Data;

	float GetDuration() const;
};

/**
 * Состояние игрока, которое переживает его тело: цвет куртки, «забран ли скинволкером»
 * и записанные фразы его голоса — их потом повторяет скинволкер.
 *
 * Фразы пишет компьютер самого игрока со своего микрофона,
 * отправляет серверу кусками, а сервер раздаёт их всем — чтобы скинволкер мог «заговорить» сразу.
 */
UCLASS()
class HORHORGAME_API AHorrorPlayerState : public APlayerState
{
	GENERATED_BODY()

public:
	AHorrorPlayerState();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** Номер цвета куртки (0..3), раздаёт режим игры. */
	UPROPERTY(Replicated, BlueprintReadOnly, Category = "Horror")
	int32 ColorIndex = 0;

	UFUNCTION(BlueprintPure, Category = "Horror")
	bool IsTaken() const { return bTaken; }

	/** Сервер: скинволкер забрал игрока. */
	void SetTaken();

	/** Этот игрок играет за скинволкера (его голос остальные не слышат). */
	bool IsMonster() const { return bMonster; }

	UPROPERTY(Replicated)
	bool bMonster = false;

	static FLinearColor GetParkaColor(int32 Index);

	// ------------------------------------------------ голос для скинволкера

	void ToggleMic();
	void ToggleEcho();
	bool MicEnabled() const { return Capture.IsValid(); }
	bool EchoEnabled() const { return bEcho; }
	bool MicFailed() const { return bMicFailed; }
	bool Speaking() const;
	void PlayPacket(const TArray<uint8>& Data);
	int32 ReceivedPackets = 0;
	int32 HeardEchoes = 0;
	int32 EchoCount() const { return Clips.Num(); }
	static constexpr int32 VoiceSampleRate = 8000;

	bool HasVoiceClips() const { return Clips.Num() > 0; }
	int32 GetRandomClipId() const;
	const FVoiceClip* FindClip(int32 Id) const;

	/** Звук из записанной фразы (для проигрывания где угодно). */
	static USoundWave* MakeSound(UObject* Outer, const FVoiceClip& Clip);

protected:
	UPROPERTY(ReplicatedUsing = OnRep_Taken)
	bool bTaken = false;

	/** Живые больше не слышат забранного (мёртвые слышат всех). */
	UFUNCTION()
	void OnRep_Taken();

private:
	void StopCapture();
	void StreamFrame(const int16* Samples, int32 Num, bool bSpeech);
	void StopPlayback();

	UFUNCTION(Server, Unreliable)
	void ServerSpeech(const TArray<uint8>& Data);
	UFUNCTION(Server, Reliable)
	void ServerClearEcho();
	UFUNCTION(NetMulticast, Reliable)
	void MulticastClearEcho();

	UPROPERTY(Transient)
	TObjectPtr<class USoundWaveProcedural> Stream;
	UPROPERTY(Transient)
	TObjectPtr<class UAudioComponent> Speaker;
	TArray<uint8> Packet;
	TArray<int16> TestSamples;
	int32 TestPosition = 0;
	float VoiceUntil = -1.f;
	float LastPacket = -10.f;
	float PacketBudget = 3200.f;
	float LastBudgetTime = 0.f;
	bool bEcho = true;
	bool bMicFailed = false;
	bool bTestVoice = false;
	bool IsLocalPlayerState() const;
	void StartCapture();
	void ReadMicrophone(float DeltaSeconds);
	void ProcessFrame(const int16* Samples, int32 Num);
	void FinishSegment();
	void SubmitClip(const TArray<int16>& Samples);
	void StoreClip(int32 Id, TArray<uint8>&& Data);
	void ReceiveChunk(int32 ClipId, int32 Index, int32 Count, const TArray<uint8>& Data);
	void SendFakeClip();

	UFUNCTION(Server, Reliable)
	void ServerVoiceChunk(int32 ClipId, int32 Index, int32 Count, const TArray<uint8>& Data);

	UFUNCTION(NetMulticast, Reliable)
	void MulticastVoiceChunk(int32 ClipId, int32 Index, int32 Count, const TArray<uint8>& Data);

	TArray<FVoiceClip> Clips;
	TMap<int32, TArray<TArray<uint8>>> Pending;

	TSharedPtr<IVoiceCapture> Capture;
	TArray<int16> Carry;      // необработанный хвост с микрофона (16 кГц)
	TArray<int16> Segment;    // текущая фраза (8 кГц)
	int32 SpeechFrames = 0;
	float SilenceTime = 0.f;
	float NoiseFloor = 300.f;
	float NextClipTime = 0.f;
	int32 NextClipId = 1;
	int32 FakeClipsSent = 0;
	bool bCaptureTried = false;
	FTimerHandle FakeVoiceTimer;
};
