#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameStateBase.h"
#include "HorrorArt.h"
#include "HorrorGameState.generated.h"

class ADirectionalLight;
class AExponentialHeightFog;

/** Главы сюжета «Чёрный Перевал». */
UENUM(BlueprintType)
enum class EStoryStage : uint8
{
	Drive,      // 1. едем по перевалу к посёлку
	Town,       // 2. пустой посёлок: записки деда
	FindCabin,  // 3. фонари в лес
	Cabin,      // 4. хижина: печь и дневник
	Night,      // 5. долгая ночь: не дать огню погаснуть
	Lair,       // 6. логово: сжечь первую шкуру
	Victory,    // концовка: рассвет
	Lost        // концовка: забрал всех
};

/** Строчка субтитров (у каждого клиента своя очередь). */
struct FStorySubtitle
{
	FString Speaker;
	FString Text;
	FLinearColor Color = FLinearColor::White;
	float Duration = 4.f;
	float Shown = -1.f; // когда начали показывать (локальное время)
};

/**
 * Общее для всех состояние сюжета: глава, записки, огонь в печи, ночь, факел, шкура.
 * Сервер меняет его (режим игры), клиенты рисуют по нему HUD и меняют рассвет.
 */
UCLASS()
class HORHORGAME_API AHorrorGameState : public AGameStateBase
{
	GENERATED_BODY()

public:
	AHorrorGameState();

	virtual void Tick(float DeltaSeconds) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	static constexpr float MaxFireFuel = 90.f;

	UPROPERTY(ReplicatedUsing = OnRep_Stage, BlueprintReadOnly, Category = "Story")
	EStoryStage Stage = EStoryStage::Drive;

	UPROPERTY(Replicated, BlueprintReadOnly, Category = "Story")
	int32 NotesFound = 0;

	UPROPERTY(Replicated, BlueprintReadOnly, Category = "Story")
	int32 NotesTotal = 3;

	/** Какие записки найдены (бит на записку) — для страницы «Записки» в паузе. */
	UPROPERTY(Replicated, BlueprintReadOnly, Category = "Story")
	int32 NotesMask = 0;

	UPROPERTY(Replicated, BlueprintReadOnly, Category = "Story")
	bool bStoveLit = false;

	UPROPERTY(Replicated, BlueprintReadOnly, Category = "Story")
	bool bJournalRead = false;

	/** Сколько секунд ещё гореть огню в печи. */
	UPROPERTY(Replicated, BlueprintReadOnly, Category = "Story")
	float FireFuel = 0.f;

	/** Серверное время рассвета (глава «Ночь»). */
	UPROPERTY(Replicated, BlueprintReadOnly, Category = "Story")
	float NightEndTime = 0.f;

	UPROPERTY(Replicated, BlueprintReadOnly, Category = "Story")
	float NightDuration = 210.f;

	/** 0..1 — насколько сгорела шкура. */
	UPROPERTY(Replicated, BlueprintReadOnly, Category = "Story")
	float BurnProgress = 0.f;

	UPROPERTY(Replicated, BlueprintReadOnly, Category = "Story")
	bool bBurning = false;

	/** Кто несёт факел (nullptr — факел в печи). */
	UPROPERTY(Replicated, BlueprintReadOnly, Category = "Story")
	TObjectPtr<APlayerState> TorchHolder;

	/** Серверное время, когда наступила концовка (для отсчёта до новой партии). */
	UPROPERTY(Replicated, BlueprintReadOnly, Category = "Story")
	float EndTime = 0.f;

	UPROPERTY(Replicated, BlueprintReadOnly, Category = "Story")
	float RestartDelay = 30.f;

	bool IsFireBurning() const { return bStoveLit && FireFuel > 0.f; }
	bool IsEnding() const { return Stage == EStoryStage::Victory || Stage == EStoryStage::Lost; }
	float GetNightTimeLeft() const;
	float GetRestartTimeLeft() const;

	/** Сервер: перейти в главу (OnRep вызываем сами — на хосте он не срабатывает). */
	void SetStage(EStoryStage NewStage);

	static FString GetChapterTitle(EStoryStage InStage);
	FString GetObjective() const;
	FString GetObjectiveDetail() const;

	/** Всем: строчка субтитров. */
	UFUNCTION(NetMulticast, Reliable)
	void MulticastSubtitle(const FString& Speaker, const FString& Text, float Duration, FLinearColor Color);

	/** Всем: звук в точке (или 2D). */
	UFUNCTION(NetMulticast, Unreliable)
	void MulticastSfx(ESfx Sfx, FVector_NetQuantize Location, bool b2D, float Volume, float Range);

	// --- локально у каждого клиента (для HUD)
	TArray<FStorySubtitle> Subtitles;
	float StageChangedAt = -100.f;   // локальное время смены главы — показать заставку главы
	float DawnAlpha = 0.f;

private:
	UFUNCTION()
	void OnRep_Stage();

	void UpdateDawn(float DeltaSeconds);

	TWeakObjectPtr<ADirectionalLight> Moon;
	TWeakObjectPtr<AExponentialHeightFog> Fog;
	FLinearColor MoonNightColor = FLinearColor(0.62f, 0.72f, 1.f);
	float MoonNightIntensity = 3.f;
	bool bLightsFound = false;
};
