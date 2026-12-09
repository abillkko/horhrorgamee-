#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "Skinwalker.generated.h"

class AHorrorCharacter;
class AHorrorPlayerState;
class USoundAttenuation;
class UMaterialInstanceDynamic;
class USpotLightComponent;
class UStaticMesh;
class UStaticMeshComponent;

UENUM(BlueprintType)
enum class ESkinwalkerState : uint8
{
	Stalking,   // крадётся за самым одиноким игроком, прячется от взглядов
	Hunting,    // бросился на жертву
	Dragging,   // тащит оглушённую жертву в лес
	Fleeing,    // отбили — убегает
	Disguised   // в шкуре забранного игрока ходит рядом с остальными
};

/**
 * Скинволкер. Вся логика — на сервере (простой «мозг» без Behavior Tree):
 *  1. крадётся и ждёт, пока кто-то отобьётся от группы;
 *  2. нападает, оглушает и тащит жертву в лес (товарищи могут отбить — E);
 *  3. дотащил — игрок «забран», а чудовище надевает его облик и возвращается к группе;
 *  4. в облике выжидает момент, когда кто-то останется один, и снова нападает.
 * Проверка (E) рядом с переодетым: при свидетелях он разоблачён и убегает,
 * один на один — хватает проверяющего.
 * Ещё он повторяет записанные фразы игроков: из леса — голосами живых, в облике — голосом забранного.
 */
UCLASS()
class HORHORGAME_API ASkinwalker : public ACharacter
{
	GENERATED_BODY()

public:
	ASkinwalker();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UFUNCTION(BlueprintPure, Category = "Skinwalker")
	ESkinwalkerState GetState() const { return State; }

	UFUNCTION(BlueprintPure, Category = "Skinwalker")
	bool LooksLikePlayer() const { return State == ESkinwalkerState::Disguised; }

	/** Сервер: игрок нажал E рядом. true — скинволкер отреагировал. */
	bool ReactToConfront(AHorrorCharacter* Who);

	/** Сервер: сразу надеть облик игрока с этим цветом куртки (для тестов). */
	void StartDisguisedAs(int32 ColorIndex);

	/** Сервер: разрешить нападение через Seconds секунд. */
	void AllowHuntAfter(float Seconds);

	UPROPERTY(EditAnywhere, Category = "Skinwalker")
	float HuntStartDelay = 90.f;

	UPROPERTY(EditAnywhere, Category = "Skinwalker")
	float HuntCooldown = 45.f;

	/** Насколько далеко (см) от ближайшего товарища игрок считается «один». */
	UPROPERTY(EditAnywhere, Category = "Skinwalker")
	float IsolationDistance = 2000.f;

	/** Если рядом с жертвой есть товарищ ближе этого — скинволкер отступает. */
	UPROPERTY(EditAnywhere, Category = "Skinwalker")
	float RegroupDistance = 900.f;

	UPROPERTY(EditAnywhere, Category = "Skinwalker")
	float StalkDistance = 3000.f;

	UPROPERTY(EditAnywhere, Category = "Skinwalker")
	float StalkSpeed = 450.f;

	UPROPERTY(EditAnywhere, Category = "Skinwalker")
	float HuntSpeed = 700.f;

	UPROPERTY(EditAnywhere, Category = "Skinwalker")
	float DragSpeed = 230.f;

	UPROPERTY(EditAnywhere, Category = "Skinwalker")
	float DisguiseSpeed = 300.f;

	UPROPERTY(EditAnywhere, Category = "Skinwalker")
	float DragDistance = 6500.f;

	UPROPERTY(EditAnywhere, Category = "Skinwalker")
	float MaxDragTime = 30.f;

	/** Сколько секунд в облике он ходит смирно, прежде чем снова охотиться. */
	UPROPERTY(EditAnywhere, Category = "Skinwalker")
	float DisguiseHuntDelay = 25.f;

	/** Пауза между повторами чужих фраз, с. */
	UPROPERTY(EditAnywhere, Category = "Skinwalker")
	FVector2D MimicInterval = FVector2D(20.f, 40.f);

	/** Дальше этого фразу скинволкера не слышно, см. */
	UPROPERTY(EditAnywhere, Category = "Skinwalker")
	float MimicRange = 3500.f;

protected:
	UPROPERTY(VisibleAnywhere, Category = "Skinwalker")
	TObjectPtr<UStaticMeshComponent> MonsterBody;

	UPROPERTY(VisibleAnywhere, Category = "Skinwalker")
	TObjectPtr<UStaticMeshComponent> DisguiseBody;

	UPROPERTY(EditAnywhere, Category = "Skinwalker")
	TSoftObjectPtr<UStaticMesh> MonsterMesh;

	UPROPERTY(EditAnywhere, Category = "Skinwalker")
	TSoftObjectPtr<UStaticMesh> DisguiseMesh;

	UPROPERTY(VisibleAnywhere, Category = "Skinwalker")
	TObjectPtr<USpotLightComponent> Flashlight;

private:
	UPROPERTY(ReplicatedUsing = OnRep_Appearance)
	ESkinwalkerState State = ESkinwalkerState::Stalking;

	UPROPERTY(ReplicatedUsing = OnRep_Appearance)
	int32 DisguiseColor = INDEX_NONE;

	UPROPERTY(Replicated)
	TObjectPtr<AHorrorCharacter> Victim;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> DisguiseMaterial;

	UPROPERTY(Transient)
	TObjectPtr<USoundAttenuation> MimicAttenuation;

	/** Чей голос у него сейчас (забранный игрок). */
	TWeakObjectPtr<AHorrorPlayerState> MimicSource;

	UFUNCTION()
	void OnRep_Appearance();
	void ApplyAppearance();
	void UpdateVisuals(float DeltaSeconds);

	// --- сервер
	void Think();
	void SetState(ESkinwalkerState NewState);
	void Retreat();
	void Grab(AHorrorCharacter* Player);
	void DropVictim();
	void FinishDrag();
	void MoveToPoint(const FVector& Goal, float AcceptRadius);
	void MoveToTarget(AActor* Goal, float AcceptRadius);
	void ScareWatchers(const TArray<AHorrorCharacter*>& Players, float DeltaSeconds);
	void TryMimic(const TArray<AHorrorCharacter*>& Players, float Now);

	/** Всем: проиграть фразу игрока Who из тела скинволкера. */
	UFUNCTION(NetMulticast, Unreliable)
	void MulticastMimic(AHorrorPlayerState* Who, int32 ClipId);

	TArray<AHorrorCharacter*> GetPrey() const;
	float GetIsolation(const AHorrorCharacter* Player, const TArray<AHorrorCharacter*>& Players) const;
	AHorrorCharacter* PickTarget(const TArray<AHorrorCharacter*>& Players) const;
	AHorrorCharacter* FindWatcher(const TArray<AHorrorCharacter*>& Players) const;
	bool IsSeenBy(const AHorrorCharacter* Player, float MaxDistance, float MinDot) const;
	FVector AwayFrom(const TArray<AHorrorCharacter*>& Players, float Distance) const;
	FVector ClampToMap(const FVector& Point) const;
	FVector FarPointToward(const FVector& Dir, float Distance) const;

	TWeakObjectPtr<AHorrorCharacter> Target;
	FVector DragGoal = FVector::ZeroVector;
	float StateTime = 0.f;
	float ThinkTimer = 0.f;
	float NextHuntTime = 0.f;
	float NextMimicTime = 0.f;
	float LastProgressTime = 0.f;
	float DirectMoveUntil = -10.f;
	float TwitchTimer = 6.f;
	float FlickerTimer = 4.f;
};
