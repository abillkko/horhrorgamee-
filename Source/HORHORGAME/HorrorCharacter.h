#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "InputActionValue.h"
#include "HumanRig.h"
#include "HorrorCharacter.generated.h"

class AHorrorCar;
class ASkinwalker;
class UCameraComponent;
class UInputAction;
class UInputMappingContext;
class UMaterialInstanceDynamic;
class USpotLightComponent;
class UStaticMesh;
class UStaticMeshComponent;
class USurvivalComponent;

/** Что сейчас с игроком. */
UENUM(BlueprintType)
enum class ESurvivorState : uint8
{
	Alive,
	Stunned,   // оглушён, лежит
	Dragged    // скинволкер тащит его в лес
};

/**
 * Игрок от первого лица. Управление создаётся прямо в коде, без ассетов:
 * WASD, мышь, пробел — прыжок, Shift — бег, F — фонарик, E — действие.
 * Другие игроки видят его тело (куртка своего цвета) и слышат голос вблизи.
 */
UCLASS()
class HORHORGAME_API AHorrorCharacter : public ACharacter
{
	GENERATED_BODY()

public:
	AHorrorCharacter();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void SetupPlayerInputComponent(UInputComponent* PlayerInputComponent) override;
	virtual void PawnClientRestart() override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UFUNCTION(BlueprintPure, Category = "Horror")
	USurvivalComponent* GetSurvival() const { return Survival; }

	UFUNCTION(BlueprintPure, Category = "Horror")
	ESurvivorState GetSurvivorState() const { return SurvivorState; }

	UFUNCTION(BlueprintPure, Category = "Horror")
	bool IsAlive() const { return SurvivorState == ESurvivorState::Alive; }

	bool HasBeam() const { return bFlashlightOn && IsAlive() && !IsInCar(); }
	int32 GetColorIndex() const;

	/** Сервер: скинволкер схватил и тащит. */
	void SetDragged(ASkinwalker* By);

	/** Сервер: отпустили — игрок лежит оглушённый StunSeconds секунд. */
	void ReleaseFromDrag(float StunSeconds);

	/** Сервер: встать (сам или товарищ поднял). */
	void Recover();

	/** Сервер: сесть в машину на место Seat / выйти в точке Spot. */
	void SitInCar(AHorrorCar* InCar, int32 Seat);
	void LeaveCar(const FVector& Spot);

	AHorrorCar* GetCar() const { return Car; }
	bool IsInCar() const { return Car != nullptr; }
	bool IsDriving() const { return Car != nullptr && CarSeat == 0; }
	int32 GetCarSeat() const { return CarSeat; }

	/** Водитель-клиент сообщает серверу, где машина. */
	void SendCarMove(AHorrorCar* InCar, const FVector& Location, const FRotator& Rotation, float Speed);

	/** Подсказка для HUD (только у своего игрока): что сделает E. */
	struct FInteractPrompt
	{
		FString Text;
		bool bHold = false;     // держать E
		bool bEnabled = true;   // false — просто пояснение, нажать нельзя
		bool IsSet() const { return !Text.IsEmpty(); }
	};
	FInteractPrompt GetInteractPrompt() const;

	/** Что игрок несёт. */
	bool IsCarryingLog() const { return bCarryingLog; }
	bool HasTorch() const { return bHasTorch; }

	// ---- охотничий карабин
	bool HasRifle() const { return bHasRifle; }
	/** Карабин в руках (не занят поленом или факелом, не в машине). */
	bool IsRifleReady() const { return bHasRifle && !bCarryingLog && !bHasTorch && !Car && IsAlive(); }
	int32 GetAmmo() const { return Ammo; }
	int32 GetReserveAmmo() const { return ReserveAmmo; }
	bool IsReloading() const { return bReloading; }
	bool IsAiming() const { return bAiming && IsRifleReady(); }
	/** 0..1 — насколько смотрит в оптику. */
	float GetAimAlpha() const { return AimAlpha; }
	/** Сервер: патроны из коробки. */
	void GiveAmmo(int32 Rounds);
	/** Сервер: сбит с ног ударом лапы. */
	void Knockdown(float Seconds);

	static constexpr int32 MagazineSize = 5;

	/** Сервер. */
	void SetCarryingLog(bool bCarry);
	void SetTorch(bool bTorch);

	/** Держит ли сейчас E (для шкалы удержания в HUD). */
	bool IsHoldingInteract() const { return bInteractHeld; }

	/** Ближайший сюжетный предмет, с которым можно что-то сделать. */
	class AStoryInteractable* FindInteractable() const;

	/** Применить настройки (FOV, яркость) — после изменения в меню. */
	void ApplySettings();

protected:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Horror")
	TObjectPtr<UCameraComponent> Camera;

	/** Тело, которое видят другие (себя игрок не видит): узел, на нём части SM_Player_* с суставами. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Horror")
	TObjectPtr<USceneComponent> Body;

	/** Запасная цельная модель, если частей тела нет. */
	UPROPERTY(EditAnywhere, Category = "Horror")
	TSoftObjectPtr<UStaticMesh> BodyMesh;

	UPROPERTY(Transient)
	TArray<TObjectPtr<USceneComponent>> BodyParts;

	FHumanAnim BodyAnim;

	/** Собрать тело (на сервере без экрана — не нужно). */
	void BuildBody();

	/** Поза тела: шаг, бег, взгляд, факел, полено, оглушён, тащат. */
	void UpdateBodyAnimation(float DeltaSeconds);

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Horror")
	TObjectPtr<USpotLightComponent> Flashlight;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Horror")
	TObjectPtr<USurvivalComponent> Survival;

	UPROPERTY(EditAnywhere, Category = "Horror|Movement")
	float WalkSpeed = 300.f;

	UPROPERTY(EditAnywhere, Category = "Horror|Movement")
	float SprintSpeed = 550.f;

	/** На сильном морозе игрок двигается медленнее (множитель при Cold = 100). */
	UPROPERTY(EditAnywhere, Category = "Horror|Movement")
	float FrozenSpeedMultiplier = 0.5f;

private:
	void BuildInput();
	void Move(const FInputActionValue& Value);
	void StopMove(const FInputActionValue& Value);
	AHorrorCar* FindCarNearby() const;
	void Look(const FInputActionValue& Value);
	void DoJump();
	void StartSprint();
	void StopSprint();
	void Interact();
	void InteractReleased();
	void ToggleFlashlight();
	void FirePressed();
	void AimPressed();
	void AimReleased();
	void ReloadPressed();
	void UpdateRifle(float DeltaSeconds);
	bool TraceShot(const FVector& Start, const FVector& Dir, FVector& OutHit, AActor*& OutActor, bool& bOutHead) const;

	UFUNCTION(Server, Reliable)
	void ServerFire(FVector_NetQuantize Start, FVector_NetQuantizeNormal Dir);

	UFUNCTION(Server, Reliable)
	void ServerReload();

	UFUNCTION(Server, Reliable)
	void ServerSetAiming(bool bNewAiming);

	UFUNCTION(NetMulticast, Unreliable)
	void MulticastShotFx(FVector_NetQuantize Hit, bool bFlesh);

	void FinishReload();

	UPROPERTY(Replicated)
	bool bHasRifle = true;

	UPROPERTY(Replicated)
	uint8 Ammo = MagazineSize;

	UPROPERTY(Replicated)
	uint8 ReserveAmmo = 10;

	UPROPERTY(Replicated)
	bool bReloading = false;

	UPROPERTY(Replicated)
	bool bAiming = false;

	float AimAlpha = 0.f;
	float Recoil = 0.f;
	float MuzzleFlash = 0.f;
	float NextShotTime = 0.f;
	float ServerNextShotTime = 0.f;
	FTimerHandle ReloadHandle;

	UPROPERTY(Transient)
	TObjectPtr<USceneComponent> HeldRifleFP;

	UPROPERTY(Transient)
	TObjectPtr<USceneComponent> HeldRifleTP;

	UPROPERTY(Transient)
	TObjectPtr<class UPointLightComponent> MuzzleLight;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> FireAction;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> AimAction;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> ReloadAction;
	void UpdateCarried();
	void UpdateSpeed();
	void UpdateScreenEffects(float DeltaSeconds);
	void UpdateColor();

	/** Шаги: снег снаружи, доски в хижине. */
	void UpdateFootsteps(float DeltaSeconds);

	/** Ветер вокруг своего игрока: в хижине и машине — глуше. */
	void UpdateWind(float DeltaSeconds);

	class ACabin* FindCabin() const;
	void ApplySurvivorState();

	UFUNCTION(Server, Reliable)
	void ServerSetSprinting(bool bNewSprinting);

	UFUNCTION(Server, Reliable)
	void ServerInteract();

	UFUNCTION(Server, Reliable)
	void ServerInteractReleased();

	UFUNCTION()
	void OnRep_Carried();

	UFUNCTION(Server, Reliable)
	void ServerSetFlashlight(bool bOn);

	UFUNCTION()
	void OnRep_SurvivorState();

	UFUNCTION(Server, Unreliable)
	void ServerCarMove(AHorrorCar* InCar, FVector_NetQuantize10 Location, FRotator Rotation, float Speed);

	UFUNCTION()
	void OnRep_Flashlight();

	UFUNCTION()
	void OnRep_Car();

	UFUNCTION(Client, Reliable)
	void ClientLeaveCar(FVector Spot);

	UPROPERTY(Replicated)
	bool bSprinting = false;

	UPROPERTY(ReplicatedUsing = OnRep_SurvivorState)
	ESurvivorState SurvivorState = ESurvivorState::Alive;

	UPROPERTY(ReplicatedUsing = OnRep_Flashlight)
	bool bFlashlightOn = true;

	UPROPERTY(ReplicatedUsing = OnRep_Car)
	TObjectPtr<AHorrorCar> Car;

	UPROPERTY(Replicated)
	int32 CarSeat = INDEX_NONE;

	UPROPERTY(ReplicatedUsing = OnRep_Carried)
	bool bCarryingLog = false;

	UPROPERTY(ReplicatedUsing = OnRep_Carried)
	bool bHasTorch = false;

	bool bInteractHeld = false;

	/** Что в руках: видно себе (у камеры) и другим (у тела). */
	UPROPERTY(Transient)
	TArray<TObjectPtr<USceneComponent>> HeldParts;

	UPROPERTY(Transient)
	TObjectPtr<USceneComponent> HeldLogFP;

	UPROPERTY(Transient)
	TObjectPtr<USceneComponent> HeldLogTP;

	UPROPERTY(Transient)
	TObjectPtr<USceneComponent> HeldTorchFP;

	UPROPERTY(Transient)
	TObjectPtr<USceneComponent> HeldTorchTP;

	UPROPERTY(Transient)
	TObjectPtr<class UPointLightComponent> TorchLight;

	UPROPERTY(Transient)
	TObjectPtr<class UStaticMeshComponent> TorchFlameFP;

	UPROPERTY(Transient)
	TObjectPtr<class UStaticMeshComponent> TorchFlameTP;

	float LastCarYaw = 0.f;
	bool bHadCarYaw = false;
	int32 AppliedColor = INDEX_NONE;
	float CaptureFx = 0.f;
	FTimerHandle RecoverHandle;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> ParkaMaterial;

	UPROPERTY(Transient)
	TObjectPtr<class UAudioComponent> WindAudio;

	float StepDistance = 0.f;
	float WindLevel = -1.f;
	float WindCutoff = 20000.f;

	UPROPERTY(Transient)
	TObjectPtr<UInputMappingContext> MappingContext;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> MoveAction;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> LookAction;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> JumpAction;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> SprintAction;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> InteractAction;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> FlashlightAction;
};
