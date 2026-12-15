#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "HorrorArt.h"
#include "WildAnimal.generated.h"

/**
 * Лесной зверь: бродит, щиплет мох из-под снега и убегает от людей и от чудовища.
 * Волки держатся поодаль, смотрят и иногда воют.
 * Главное правило леса: настоящий зверь боится человека. Тот, кто не убегает, — скинволкер.
 */
UCLASS()
class HORHORGAME_API AWildAnimal : public ACharacter
{
	GENERATED_BODY()

public:
	AWildAnimal();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** Задать до FinishSpawning. */
	void InitKind(EAnimalKind InKind, uint8 Variant = 0)
	{
		Kind = InKind;
		DeerVariant = Variant;
	}
	EAnimalKind GetKind() const { return Kind; }

	/** Сервер: напугать (например, рядом закричал скинволкер). */
	void Scare(const FVector& From);

	/** Сервер: подстрелен из карабина. */
	void Kill(const FVector& From);
	bool IsDead() const { return bDead; }

private:
	enum class EMode : uint8 { Wander, Graze, Flee, Watch };

	UPROPERTY(Replicated)
	EAnimalKind Kind = EAnimalKind::Deer;

	UPROPERTY(Replicated)
	uint8 DeerVariant = 0;

	UPROPERTY(Replicated)
	bool bGrazing = false;

	UPROPERTY(ReplicatedUsing = OnRep_Dead)
	bool bDead = false;

	UFUNCTION()
	void OnRep_Dead();

	UPROPERTY(VisibleAnywhere, Category = "Animal")
	TObjectPtr<USceneComponent> VisualRoot;

	UPROPERTY(Transient)
	TArray<TObjectPtr<USceneComponent>> Parts;

	FAnimalRig Rig;

	// --- сервер
	void Think();
	void SetMode(EMode NewMode, float Duration);
	void MoveTo(const FVector& Goal, float AcceptRadius);
	void StopMoving();
	bool FindThreat(FVector& OutLocation, float& OutDistance) const;
	FVector ClampToMap(const FVector& Point) const;

	float WalkSpeed() const;
	float RunSpeed() const;
	float FleeRadius() const;

	EMode Mode = EMode::Wander;
	FVector Home = FVector::ZeroVector;
	FVector WatchTarget = FVector::ZeroVector;
	float ModeUntil = 0.f;
	float AnimationTime = 0.f;
	float ThinkTimer = 0.f;
	float DormantCheck = 0.f;
	bool bDormant = false;
	float NextHowlTime = 0.f;
	float StepDistance = 0.f;
};
