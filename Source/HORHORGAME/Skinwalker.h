#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "HorrorArt.h"
#include "HumanRig.h"
#include "InputActionValue.h"
#include "Skinwalker.generated.h"

class ACabin;
class AHorrorCharacter;
class AHorrorGameState;
class AHorrorPlayerState;
class UPointLightComponent;
class USoundAttenuation;
class UMaterialInstanceDynamic;
class USpotLightComponent;
class UStaticMesh;
class UStaticMeshComponent;
class UCameraComponent;
class USpringArmComponent;
class UInputAction;
class UInputMappingContext;

UENUM(BlueprintType)
enum class ESkinwalkerState : uint8
{
	Stalking,   // крадётся за самым одиноким игроком, прячется от взглядов
	Hunting,    // бросился на жертву
	Dragging,   // тащит оглушённую жертву в лес
	Fleeing,    // отбили — убегает
	Disguised,  // в шкуре забранного игрока ходит рядом с остальными
	AnimalForm, // притворяется зверем: оленем, лисой, волком... но не боится людей
	Dying       // шкура сгорела — конец
};

/**
 * Скинволкер. Вся логика — на сервере (простой «мозг» без Behavior Tree):
 *  1. крадётся и ждёт, пока кто-то отобьётся от группы;
 *  2. нападает, оглушает и тащит жертву в лес (товарищи могут отбить — E, или отпугнуть факелом);
 *  3. дотащил — игрок «забран», а чудовище надевает его облик и возвращается к группе;
 *  4. в облике выжидает момент, когда кто-то останется один, и снова нападает.
 * Ещё он превращается в зверей. Настоящий зверь убегает от людей, а этот стоит и смотрит:
 * подойдёшь один — сбросит шкуру и схватит, подойдёте вдвоём — с криком убежит.
 * Огня боится: тех, кто в тёплой хижине и с факелом, не трогает.
 * Повторяет записанные фразы игроков: из леса — голосами живых, в облике — голосом забранного.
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
	virtual void SetupPlayerInputComponent(UInputComponent* PlayerInputComponent) override;
	virtual void PawnClientRestart() override;
	virtual void PossessedBy(AController* NewController) override;

	/** Сервер: попали из карабина. Пулей его не убить — только ранить и прогнать. */
	void TakeShot(AHorrorCharacter* Shooter, const FVector& Where, bool bHead);

	/** Сервер: где-то рядом выстрелили — запоминает, откуда. */
	void HeardShot(AHorrorCharacter* Shooter);

	float GetHealthAlpha() const { return Health / MaxHealth; }

	/** Им управляет игрок. */
	bool IsPlayerMonster() const { return IsPlayerControlled(); }

	/** Для подсказок игроку-чудовищу. */
	bool HasStolenSkin() const { return StolenColor != INDEX_NONE; }
	float GetHuntCountdown() const;
	float GetAttackCooldown() const;
	float GetPounceCooldown() const;

	UFUNCTION(BlueprintPure, Category = "Skinwalker")
	ESkinwalkerState GetState() const { return State; }

	UFUNCTION(BlueprintPure, Category = "Skinwalker")
	bool LooksLikePlayer() const { return State == ESkinwalkerState::Disguised; }

	/** В своём настоящем облике (от него бегут звери). */
	bool IsInMonsterForm() const { return State != ESkinwalkerState::Disguised && State != ESkinwalkerState::AnimalForm; }

	EAnimalKind GetAnimalKind() const { return State == ESkinwalkerState::AnimalForm ? AnimalKind : EAnimalKind::None; }

	/** Сервер: игрок нажал E рядом. true — скинволкер отреагировал. */
	bool ReactToConfront(AHorrorCharacter* Who);

	/** Сервер: сразу надеть облик игрока с этим цветом куртки (для тестов). */
	void StartDisguisedAs(int32 ColorIndex);

	/** Сервер: сразу стать зверем (для тестов). */
	void StartAnimalForm(EAnimalKind Kind);
	bool WaitOnTrail(const FVector& Location, const FVector& Facing);
	uint8 GetBeamTicks() const { return BeamTicks; }

	/** Сервер: разрешить нападение через Seconds секунд. */
	void AllowHuntAfter(float Seconds);

	/** Сервер: ярость — нападает, не дожидаясь, пока кто-то останется один (погас огонь, горит шкура). */
	void SetRage(bool bInRage) { bRage = bInRage; }

	/** Сервер: шкура сгорела. */
	void Die();

	/** Сервер: убежать в лес (рассвет). */
	void FleeToWoods(float HuntDelay);

	UPROPERTY(EditAnywhere, Category = "Skinwalker")
	float MaxHealth = 100.f;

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
	float AnimalSpeed = 210.f;

	UPROPERTY(EditAnywhere, Category = "Skinwalker")
	float DragDistance = 6500.f;

	UPROPERTY(EditAnywhere, Category = "Skinwalker")
	float MaxDragTime = 30.f;

	/** Сколько секунд в облике он ходит смирно, прежде чем снова охотиться. */
	UPROPERTY(EditAnywhere, Category = "Skinwalker")
	float DisguiseHuntDelay = 25.f;

	/** Как часто он оборачивается зверем и сколько ходит в шкуре, с. */
	UPROPERTY(EditAnywhere, Category = "Skinwalker")
	FVector2D AnimalFormInterval = FVector2D(30.f, 60.f);

	UPROPERTY(EditAnywhere, Category = "Skinwalker")
	FVector2D AnimalFormDuration = FVector2D(45.f, 80.f);

	/** Пауза между повторами чужих фраз, с. */
	UPROPERTY(EditAnywhere, Category = "Skinwalker")
	FVector2D MimicInterval = FVector2D(20.f, 40.f);

	/** Дальше этого фразу скинволкера не слышно, см. */
	UPROPERTY(EditAnywhere, Category = "Skinwalker")
	float MimicRange = 3500.f;

protected:
	/** Чудовище: узел, на нём части SM_Skinwalker_* с суставами. */
	UPROPERTY(VisibleAnywhere, Category = "Skinwalker")
	TObjectPtr<USceneComponent> MonsterBody;

	/** Облик забранного игрока: части SM_Player_*. */
	UPROPERTY(VisibleAnywhere, Category = "Skinwalker")
	TObjectPtr<USceneComponent> DisguiseBody;

	/** Сюда собирается облик зверя. */
	UPROPERTY(VisibleAnywhere, Category = "Skinwalker")
	TObjectPtr<USceneComponent> AnimalRoot;

	UPROPERTY(EditAnywhere, Category = "Skinwalker")
	TSoftObjectPtr<UStaticMesh> MonsterMesh;

	UPROPERTY(EditAnywhere, Category = "Skinwalker")
	TSoftObjectPtr<UStaticMesh> DisguiseMesh;

	UPROPERTY(VisibleAnywhere, Category = "Skinwalker")
	TObjectPtr<USpotLightComponent> Flashlight;

	/** Камера игрока-чудовища (за спиной). */
	UPROPERTY(VisibleAnywhere, Category = "Skinwalker")
	TObjectPtr<USpringArmComponent> CameraBoom;

	UPROPERTY(VisibleAnywhere, Category = "Skinwalker")
	TObjectPtr<UCameraComponent> MonsterCamera;

	/** Горит, когда сгорает шкура. */
	UPROPERTY(VisibleAnywhere, Category = "Skinwalker")
	TObjectPtr<UPointLightComponent> BurnLight;

private:
	UPROPERTY(ReplicatedUsing = OnRep_Appearance)
	ESkinwalkerState State = ESkinwalkerState::Stalking;

	UPROPERTY(ReplicatedUsing = OnRep_Appearance)
	int32 DisguiseColor = INDEX_NONE;

	UPROPERTY(ReplicatedUsing = OnRep_Appearance)
	EAnimalKind AnimalKind = EAnimalKind::None;

	UPROPERTY(Replicated)
	TObjectPtr<AHorrorCharacter> Victim;

	UPROPERTY(Replicated)
	float Health = 100.f;

	UPROPERTY(Replicated)
	int32 StolenColor = INDEX_NONE;

	UPROPERTY(Replicated)
	bool bPlayerSprint = false;

	/** Сервер → владельцу: таймеры для подсказок. */
	UPROPERTY(Replicated)
	float ReplicatedHuntTime = 0.f;

	UPROPERTY(Replicated)
	float ReplicatedAttackTime = 0.f;

	UPROPERTY(Replicated)
	float ReplicatedPounceTime = 0.f;

	UPROPERTY(Replicated)
	float StaggerUntil = 0.f;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> DisguiseMaterial;

	UPROPERTY(Transient)
	TObjectPtr<USoundAttenuation> MimicAttenuation;

	UPROPERTY(Transient)
	TArray<TObjectPtr<USceneComponent>> AnimalParts;

	FAnimalRig AnimalRig;

	UPROPERTY(Transient)
	TArray<TObjectPtr<USceneComponent>> BodyParts;

	FHumanAnim MonsterAnim;
	FHumanAnim DisguiseAnim;
	float RageLevel = 0.f;
	float JawLevel = 0.f;

	void BuildBodies();
	EAnimalKind BuiltAnimal = EAnimalKind::None;

	/** Чей голос у него сейчас (забранный игрок). */
	TWeakObjectPtr<AHorrorPlayerState> MimicSource;

	UFUNCTION()
	void OnRep_Appearance();
	void ApplyAppearance();
	void RebuildAnimal();
	void UpdateVisuals(float DeltaSeconds);

	// --- умный ИИ
	/** Точка для слежки: за спиной жертвы, скрытая от глаз всех игроков деревьями. */
	FVector FindStalkPoint(const AHorrorCharacter* T, const TArray<AHorrorCharacter*>& Prey);
	bool IsHiddenFrom(const FVector& Point, const TArray<AHorrorCharacter*>& Prey) const;
	/** Как подойти к жертве, которая целится: зигзагом и сбоку. */
	FVector ChargePoint(const AHorrorCharacter* T, float Now);
	bool TryPounce(AHorrorCharacter* T, float Now);
	void Swipe(AHorrorCharacter* T);
	float Aggression() const;
	float SpawnTime = 0.f;
	float LastHurtTime = -100.f;
	float LastShotTime = -100.f;
	FVector LastShotFrom = FVector::ZeroVector;
	int32 Wounds = 0;
	FVector StalkPoint = FVector::ZeroVector;
	float NextStalkPointTime = 0.f;
	float NextPounceTime = 0.f;
	float NextSwipeTime = 0.f;
	float NextZigTime = 0.f;
	float ZigSide = 1.f;

	// --- игрок-чудовище
	void PlayerServerTick(float DeltaSeconds);
	void UpdatePlayerSpeed();
	void BuildInput();
	void PlayerMove(const FInputActionValue& Value);
	void PlayerLook(const FInputActionValue& Value);
	void PlayerSprintOn();
	void PlayerSprintOff();
	void PlayerAttack() { ServerAttack(); }
	void PlayerPounce() { ServerPounce(); }
	void PlayerAnimal() { ServerToggleAnimal(); }
	void PlayerDisguise() { ServerToggleDisguise(); }
	void PlayerMimic() { ServerMimic(); }
	void PlayerHowl() { ServerHowl(); }

	UFUNCTION(Server, Reliable) void ServerSetSprint(bool bOn);
	UFUNCTION(Server, Reliable) void ServerAttack();
	UFUNCTION(Server, Reliable) void ServerPounce();
	UFUNCTION(Server, Reliable) void ServerToggleAnimal();
	UFUNCTION(Server, Reliable) void ServerToggleDisguise();
	UFUNCTION(Server, Reliable) void ServerMimic();
	UFUNCTION(Server, Reliable) void ServerHowl();

	float NextPlayerFormTime = 0.f;
	float NextPlayerMimicTime = 0.f;
	float NextPlayerHowlTime = 0.f;

	UPROPERTY(Transient) TObjectPtr<UInputMappingContext> MappingContext;
	UPROPERTY(Transient) TObjectPtr<UInputAction> MoveAction;
	UPROPERTY(Transient) TObjectPtr<UInputAction> LookAction;
	UPROPERTY(Transient) TObjectPtr<UInputAction> SprintAction;
	UPROPERTY(Transient) TObjectPtr<UInputAction> AttackAction;
	UPROPERTY(Transient) TObjectPtr<UInputAction> PounceAction;
	UPROPERTY(Transient) TObjectPtr<UInputAction> AnimalAction;
	UPROPERTY(Transient) TObjectPtr<UInputAction> DisguiseAction;
	UPROPERTY(Transient) TObjectPtr<UInputAction> MimicAction;
	UPROPERTY(Transient) TObjectPtr<UInputAction> HowlAction;

	// --- сервер
	void Think();
	void SetState(ESkinwalkerState NewState);
	void Retreat();
	void Grab(AHorrorCharacter* Player);
	void DropVictim();
	void FinishDrag();
	void BecomeAnimal(EAnimalKind Kind);
	void LeaveAnimalForm(bool bScream);
	void RevealAndHunt(AHorrorCharacter* Player);
	void MoveToPoint(const FVector& Goal, float AcceptRadius);
	void MoveToTarget(AActor* Goal, float AcceptRadius);
	void StopMoving();
	void ScareWatchers(const TArray<AHorrorCharacter*>& Players, float DeltaSeconds);
	void ScareAnimals(float Radius);
	void TryMimic(const TArray<AHorrorCharacter*>& Players, float Now);
	void TryKnock(const TArray<AHorrorCharacter*>& Players, float Now);
	EAnimalKind PickAnimal() const;

	/** Всем: проиграть фразу игрока Who из тела скинволкера. */
	UFUNCTION(NetMulticast, Unreliable)
	void MulticastMimic(AHorrorPlayerState* Who, int32 ClipId);

	/** Всем: эффект превращения (в зверя или обратно). */
	UFUNCTION(NetMulticast, Unreliable)
	void MulticastTransformFx(bool bIntoAnimal);

	TArray<AHorrorCharacter*> GetPrey() const;

	/** Рык на охоте, плач в ночном лесу (сервер, всем клиентам). */
	void UpdateSounds(const TArray<AHorrorCharacter*>& Prey, float Now);
	float GetIsolation(const AHorrorCharacter* Player, const TArray<AHorrorCharacter*>& Players) const;
	AHorrorCharacter* PickTarget(const TArray<AHorrorCharacter*>& Players) const;
	AHorrorCharacter* NearestReachable(const TArray<AHorrorCharacter*>& Players) const;
	AHorrorCharacter* FindWatcher(const TArray<AHorrorCharacter*>& Players) const;
	AHorrorCharacter* FindTorchBearer(const TArray<AHorrorCharacter*>& Players, float Radius) const;
	bool IsReachable(const AHorrorCharacter* Player) const;
	bool IsSeenBy(const AHorrorCharacter* Player, float MaxDistance, float MinDot) const;
	ACabin* GetCabin() const;
	AHorrorGameState* GetStory() const;
	FVector AwayFrom(const TArray<AHorrorCharacter*>& Players, float Distance) const;
	FVector ClampToMap(const FVector& Point) const;
	FVector KeepOutOfCabin(const FVector& Point) const;
	FVector FarPointToward(const FVector& Dir, float Distance) const;

	TWeakObjectPtr<AHorrorCharacter> Target;
	mutable TWeakObjectPtr<ACabin> CachedCabin;
	FVector DragGoal = FVector::ZeroVector;
	FVector WanderGoal = FVector::ZeroVector;
	float StateTime = 0.f;
	float ThinkTimer = 0.f;
	float NextHuntTime = 0.f;
	UPROPERTY(Replicated)
	uint8 BeamTicks = 0;

	bool bWaitingOnTrail = false;
	bool bFirstAnimal = true;
	bool bDeerWarned = false;
	float LureUntil = 0.f;
	float SpeakingUntil = 0.f;
	float NextMimicTime = 0.f;
	float NextAnimalTime = 0.f;
	float AnimalUntil = 0.f;
	float NextKnockTime = 0.f;
	float RageReadyTime = 0.f;
	float HuntPauseUntil = 0.f;
	float NextWanderTime = 0.f;
	float LastProgressTime = 0.f;
	float DirectMoveUntil = -10.f;
	float TwitchTimer = 6.f;
	float FlickerTimer = 4.f;
	float NextWailTime = 0.f;
	float NextGrowlTime = 0.f;
	float StepDistance = 0.f;
	bool bRage = false;

	// --- эффекты (локально)
	float TransformFxStart = -100.f;
	bool bFxIntoAnimal = false;
	bool bFxActive = false;
	float DeathStart = -1.f;
};
