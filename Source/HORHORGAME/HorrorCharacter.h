#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "InputActionValue.h"
#include "HorrorCharacter.generated.h"

class UCameraComponent;
class UInputAction;
class UInputMappingContext;
class USurvivalComponent;

/**
 * Игрок от первого лица. Управление создаётся прямо в коде
 * (WASD, мышь, пробел — прыжок, Shift — бег), без ассетов.
 */
UCLASS()
class HORHORGAME_API AHorrorCharacter : public ACharacter
{
	GENERATED_BODY()

public:
	AHorrorCharacter();

	virtual void Tick(float DeltaSeconds) override;
	virtual void SetupPlayerInputComponent(UInputComponent* PlayerInputComponent) override;
	virtual void PawnClientRestart() override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UFUNCTION(BlueprintPure, Category = "Horror")
	USurvivalComponent* GetSurvival() const { return Survival; }

protected:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Horror")
	TObjectPtr<UCameraComponent> Camera;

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
	void Look(const FInputActionValue& Value);
	void StartSprint();
	void StopSprint();
	void UpdateSpeed();
	void UpdateScreenEffects();

	UFUNCTION(Server, Reliable)
	void ServerSetSprinting(bool bNewSprinting);

	UPROPERTY(Replicated)
	bool bSprinting = false;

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
};
