#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "HorrorArt.h"
#include "HorrorGameState.h"
#include "StoryText.h"
#include "HorrorGameMode.generated.h"

class ACabin;
class AHorrorCharacter;
class AHorrorGameState;
class ASkinwalker;
class AStoryInteractable;
class AStoryProp;

/**
 * Правила и «режиссёр» сюжета «Чёрный Перевал» (всё на сервере):
 *   1. Перевал — едем к посёлку, дед зовёт по рации. У посёлка глохнет мотор.
 *   2. Пустой посёлок — найти 3 записки деда у домов.
 *   3. Фонари — по цепочке фонарей найти хижину в лесу.
 *   4. Хижина — растопить печь и прочитать дневник.
 *   5. Долгая ночь — дожить до рассвета, нося дрова в печь (огонь не пускает скинволкера).
 *   6. Логово — взять факел из печи, пройти по костям на шестах и сжечь первую шкуру.
 * Концовки: рассвет (шкура сгорела) или «забрал всех». Потом карта перезапускается.
 *
 * Для проверок:
 *   -SkinwalkerTest (появится перед игроком и нападёт), =disguise (в облике), =animal (зверем);
 *   -StoryStage=Town|FindCabin|Cabin|Night|Lair — начать с главы (игроки переносятся к месту);
 *   -StoryAtLair — в главе «Логово» сразу у шкуры с факелом;  -AnimalTest — звери рядом с игроком.
 * Игроки начинают в машине; в автотестах (-AutoShot) — рядом с ней, если не задан -StartInCar.
 */
UCLASS()
class HORHORGAME_API AHorrorGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	AHorrorGameMode();

	virtual void PostLogin(APlayerController* NewPlayer) override;
	virtual void StartPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual bool PlayerCanRestart_Implementation(APlayerController* Player) override;
	virtual void RestartPlayer(AController* NewPlayer) override;
	virtual FString InitNewPlayer(APlayerController* NewPlayerController, const FUniqueNetIdRepl& UniqueId,
		const FString& Options, const FString& Portal = TEXT("")) override;

	/** Скинволкер дотащил жертву. */
	void PlayerTaken(AHorrorCharacter* Victim);

	/** Игрок нажал E у сюжетного предмета. true — что-то произошло. */
	bool HandleInteract(AHorrorCharacter* Who, AStoryInteractable* Item);

	/** Игрок отпустил E (перестал жечь шкуру). */
	void StopInteract(AHorrorCharacter* Who);

	/** Строка в субтитры всем. */
	void SayLine(const FString& Speaker, const FString& Text, float Duration);

	/** Факел потерян (несущего схватили). */
	void TorchLost(AHorrorCharacter* Who);

	UPROPERTY(EditAnywhere, Category = "Horror")
	float SkinwalkerSpawnDelay = 5.f;

	/** Сколько секунд держать факел у шкуры, чтобы она сгорела. */
	UPROPERTY(EditAnywhere, Category = "Horror")
	float BurnTime = 6.f;

	/** Сколько дерева в печи даёт растопка и одно полено, с огня. */
	UPROPERTY(EditAnywhere, Category = "Horror")
	float KindlingFuel = 60.f;

	UPROPERTY(EditAnywhere, Category = "Horror")
	float LogFuel = 30.f;

private:
	// --- подготовка мира
	void SetupStory();
	bool GroundAt(const FVector2D& XY, float& OutZ, bool* bOutRoad = nullptr) const;
	bool FindGround(const FVector& Near, FVector& OutLocation) const;
	bool PlaceCabin();
	void PlaceNotes();
	void PlaceLanterns();
	void PlaceLair();
	void SpawnAnimals();
	AStoryInteractable* SpawnInteractable(int32 Kind, int32 Index, const FVector& Location, const FRotator& Rotation);
	AStoryProp* SpawnProp(int32 Kind, const FVector& Location, const FRotator& Rotation);
	bool IsFarFromHouses(const FVector& Point, float Distance) const;
	void ApplyTestStage();

	// --- сюжет
	void GoToStage(EStoryStage NewStage);
	void UpdateStory(float DeltaSeconds);
	void UpdateFire(float DeltaSeconds);
	void UpdateBurn(float DeltaSeconds);
	void TuneSkinwalker();
	void Say(TArrayView<const FStoryLine> Lines);
	void ShowReadable(AHorrorCharacter* Who, const FString& Title, const FString& Body);
	void Win();
	void Lose();
	FString NameOf(const AHorrorCharacter* Who) const;

	AHorrorGameState* GetStory() const;
	ASkinwalker* GetSkinwalker() const;
	TArray<AHorrorCharacter*> GetLivingPlayers() const;

	void SpawnSkinwalker();
	void CheckAllTaken();
	/** Игрок за скинволкера: вселиться в чудовище (или создать его в лесу). */
	void SpawnMonsterPlayer(APlayerController* PC);
	/** Коробки патронов: у машины, в посёлке, в хижине и тайники охотников в лесу. */
	void PlaceAmmo();
	bool bMonsterSpawned = false;

	FTimerHandle SpawnTimer;
	FTimerHandle RestartTimer;
	FTimerHandle IntroTimer;
	FTimerHandle TestTimer;

	UPROPERTY(Transient)
	TObjectPtr<ACabin> Cabin;

	UPROPERTY(Transient)
	TObjectPtr<AStoryInteractable> Stove;

	UPROPERTY(Transient)
	TObjectPtr<AStoryInteractable> Hide;

	UPROPERTY(Transient)
	TArray<TObjectPtr<AActor>> Houses;

	TWeakObjectPtr<AHorrorCharacter> Burner;
	FVector TownCenter = FVector::ZeroVector;
	FVector CarStart = FVector::ZeroVector;
	FVector LairLocation = FVector::ZeroVector;
	bool bStoryReady = false;
	bool bLairPlaced = false;
	bool bLanternsPlaced = false;
	bool bFireWarned = false;
	bool bFireOut = false;
	int32 FakeGrandpaLine = 0;
	float NextFakeGrandpa = 0.f;
	float NextBurnCrack = 0.f;
};
