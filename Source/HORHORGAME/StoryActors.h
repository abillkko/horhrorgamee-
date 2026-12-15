#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "StoryActors.generated.h"

class AHorrorCharacter;
class AHorrorGameState;
class UPointLightComponent;
class UStaticMeshComponent;

/** С чем можно взаимодействовать (E). */
UENUM()
enum class EInteractKind : uint8
{
	Note,      // записка деда у дома
	Stove,     // печь в хижине: растопить, подбросить дров, взять факел
	Journal,   // дневник деда
	Woodpile,  // поленница у крыльца
	Hide,      // первая шкура в логове — сжечь
	Ammo       // коробка патронов к карабину
};

/**
 * Предмет сюжета. Модель собирается из фигур (или своя: SM_Stove, SM_Woodpile, SM_Hide...),
 * а что сделает E — решает режим игры на сервере.
 */
UCLASS()
class HORHORGAME_API AStoryInteractable : public AActor
{
	GENERATED_BODY()

public:
	AStoryInteractable();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** Задать до FinishSpawning. */
	void Init(EInteractKind InKind, int32 InIndex) { Kind = InKind; Index = InIndex; }

	EInteractKind GetKind() const { return Kind; }
	int32 GetIndex() const { return Index; }
	bool IsUsed() const { return bUsed; }

	/** Сервер: записка подобрана, шкура сгорела. */
	void SetUsed();

	/** Подсказка для игрока рядом (пусто — сейчас делать нечего). */
	FString GetHint(const AHorrorCharacter* Who) const;

	/** Можно ли нажать E (подсказка может быть и просто пояснением). */
	bool CanUse(const AHorrorCharacter* Who) const;

	/** Удерживать E (сжечь шкуру). */
	bool IsHold() const { return Kind == EInteractKind::Hide; }

	float GetUseRadius() const { return Kind == EInteractKind::Hide ? 320.f : 230.f; }

protected:
	UPROPERTY(VisibleAnywhere, Category = "Story")
	TObjectPtr<USceneComponent> Root;

	UPROPERTY(VisibleAnywhere, Category = "Story")
	TObjectPtr<UPointLightComponent> Light;

private:
	UPROPERTY(Replicated)
	EInteractKind Kind = EInteractKind::Note;

	UPROPERTY(Replicated)
	int32 Index = 0;

	UPROPERTY(ReplicatedUsing = OnRep_Used)
	bool bUsed = false;

	UFUNCTION()
	void OnRep_Used();

	void BuildVisual();
	AHorrorGameState* GetStory() const;

	UPROPERTY(Transient)
	TArray<TObjectPtr<USceneComponent>> Parts;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> FirePart;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> HidePart;

	float LightBase = 0.f;
};

/** Декорации сюжета со светом: фонари вдоль тропы, кости на шестах, бочки с огнём, логово. */
UENUM()
enum class EPropKind : uint8
{
	Lantern,
	BoneTotem,
	BarrelFire,
	Lair
};

UCLASS()
class HORHORGAME_API AStoryProp : public AActor
{
	GENERATED_BODY()

public:
	AStoryProp();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	void Init(EPropKind InKind) { Kind = InKind; }
	EPropKind GetKind() const { return Kind; }

	/** Греет ли этот предмет (бочка с огнём). */
	bool IsHeatSource() const { return Kind == EPropKind::BarrelFire; }

protected:
	UPROPERTY(VisibleAnywhere, Category = "Story")
	TObjectPtr<USceneComponent> Root;

	UPROPERTY(VisibleAnywhere, Category = "Story")
	TObjectPtr<UPointLightComponent> Light;

private:
	UPROPERTY(Replicated)
	EPropKind Kind = EPropKind::Lantern;

	UPROPERTY(Transient)
	TArray<TObjectPtr<USceneComponent>> Parts;

	float LightBase = 0.f;
	float Seed = 0.f;
};

/**
 * Хижина деда: бревенчатый дом с дверным проёмом, печью и окнами (или своя модель SM_Cabin).
 * Пока в печи горит огонь, внутри тепло, а скинволкер не может схватить тех, кто внутри.
 * Деревья вокруг сами расступаются.
 */
UCLASS()
class HORHORGAME_API ACabin : public AActor
{
	GENERATED_BODY()

public:
	ACabin();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	/** Точка внутри хижины? */
	bool IsInside(const FVector& WorldLocation) const;

	/** Внутри и печь горит — тепло и безопасно. */
	bool IsWarmInside(const FVector& WorldLocation) const;

	/** Места предметов (в системе хижины). */
	static FVector StoveSpot() { return FVector(-235.f, -150.f, 0.f); }
	static FVector JournalSpot() { return FVector(-95.f, 185.f, 78.f); }
	static FVector WoodpileSpot() { return FVector(470.f, 360.f, 0.f); }
	static FVector DoorSpot() { return FVector(380.f, 0.f, 0.f); }

	/** Сервер может поставить крыльцо, когда знает высоту земли перед дверью. */
	void SetPorchDrop(float Drop) { PorchDrop = Drop; }

	UPROPERTY(Replicated)
	float PorchDrop = 0.f;

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

protected:
	UPROPERTY(VisibleAnywhere, Category = "Cabin")
	TObjectPtr<USceneComponent> Root;

	UPROPERTY(VisibleAnywhere, Category = "Cabin")
	TObjectPtr<UPointLightComponent> InteriorLight;

private:
	void BuildCabin();

	UPROPERTY(Transient)
	TArray<TObjectPtr<USceneComponent>> Parts;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> Windows;

	bool bWasWarm = false;
	bool bVisualSet = false;
};
