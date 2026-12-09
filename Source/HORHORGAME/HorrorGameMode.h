#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "HorrorGameMode.generated.h"

class AHorrorCharacter;
class ASkinwalker;

/**
 * Правила: каждому игроку — свой цвет куртки, через несколько секунд в лесу
 * появляется скинволкер. Забранный игрок становится наблюдателем и не возрождается.
 * Забрали всех — карта перезапускается.
 *
 * Для проверок: -SkinwalkerTest (появится прямо перед игроком и сразу нападёт),
 * -SkinwalkerTest=disguise (появится в облике игрока с синей курткой).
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
	virtual bool PlayerCanRestart_Implementation(APlayerController* Player) override;
	virtual void RestartPlayer(AController* NewPlayer) override;

	/** Скинволкер дотащил жертву. */
	void PlayerTaken(AHorrorCharacter* Victim);

	UPROPERTY(EditAnywhere, Category = "Horror")
	float SkinwalkerSpawnDelay = 5.f;

	UPROPERTY(EditAnywhere, Category = "Horror")
	float RestartDelay = 10.f;

private:
	void SpawnSkinwalker();
	bool FindGround(const FVector& Near, FVector& OutLocation) const;
	void CheckAllTaken();

	FTimerHandle SpawnTimer;
	FTimerHandle RestartTimer;
};
