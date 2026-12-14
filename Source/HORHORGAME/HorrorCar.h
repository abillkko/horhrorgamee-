#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "HorrorCar.generated.h"

class AHorrorCharacter;
class UBoxComponent;
class USpotLightComponent;
class UStaticMesh;
class UStaticMeshComponent;

/** Положение машины, которое рассылает сервер (своя репликация — плавнее и без физики). */
USTRUCT()
struct FCarMoveState
{
	GENERATED_BODY()

	UPROPERTY()
	FVector_NetQuantize10 Location = FVector::ZeroVector;

	UPROPERTY()
	FRotator Rotation = FRotator::ZeroRotator;

	UPROPERTY()
	float Speed = 0.f;
};

/**
 * Машина, на которой приехали игроки. Аркадное управление без физики колёс:
 * едет по земле (трассы вниз под колёсами), упирается в ёлки, камни и дома.
 * Считает движение тот, кто за рулём (у себя на компьютере) — так руль отзывается сразу,
 * а остальным сервер рассылает положение, и они плавно его догоняют.
 * 4 места: водитель слева спереди и три пассажира.
 */
UCLASS()
class HORHORGAME_API AHorrorCar : public AActor
{
	GENERATED_BODY()

public:
	AHorrorCar();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	static constexpr int32 NumSeats = 4;

	/** Сервер: посадить на ближайшее свободное место. Возвращает номер места или INDEX_NONE. */
	int32 Enter(AHorrorCharacter* Who, bool bPreferDriver = false);

	/** Сервер: высадить рядом с машиной. */
	void Exit(AHorrorCharacter* Who);

	AHorrorCharacter* GetDriver() const;
	int32 GetSeatOf(const AHorrorCharacter* Who) const;
	bool HasFreeSeat() const;
	float GetSpeed() const { return Speed; }

	/** Место посадки (относительно машины). */
	static FVector GetSeatOffset(int32 Seat);

	/** Сервер: водитель-клиент прислал своё положение машины. */
	void ApplyDriverMove(const FVector& NewLocation, const FRotator& NewRotation, float NewSpeed);

	/** Ввод водителя: X — руль, Y — газ (-1..1). Задаёт сам водитель у себя. */
	void SetDriverInput(const FVector2D& Input) { DriverInput = Input; }

	/** Сервер: мотор заглох (кончился бензин у посёлка). */
	void KillEngine();
	bool IsEngineDead() const { return bEngineDead; }

	UPROPERTY(EditAnywhere, Category = "Car")
	TSoftObjectPtr<UStaticMesh> CarMesh;

	UPROPERTY(EditAnywhere, Category = "Car")
	float MaxSpeed = 1700.f;

	UPROPERTY(EditAnywhere, Category = "Car")
	float MaxReverseSpeed = 550.f;

	UPROPERTY(EditAnywhere, Category = "Car")
	float Acceleration = 650.f;

	UPROPERTY(EditAnywhere, Category = "Car")
	float BrakeDeceleration = 1700.f;

	UPROPERTY(EditAnywhere, Category = "Car")
	float RollingDeceleration = 300.f;

	/** Поворот руля на полной скорости поворота, градусов/с. */
	UPROPERTY(EditAnywhere, Category = "Car")
	float TurnRate = 60.f;

protected:
	UPROPERTY(VisibleAnywhere, Category = "Car")
	TObjectPtr<UBoxComponent> Box;

	UPROPERTY(VisibleAnywhere, Category = "Car")
	TObjectPtr<UStaticMeshComponent> Mesh;

	UPROPERTY(VisibleAnywhere, Category = "Car")
	TObjectPtr<USpotLightComponent> HeadlightLeft;

	UPROPERTY(VisibleAnywhere, Category = "Car")
	TObjectPtr<USpotLightComponent> HeadlightRight;

private:
	void Simulate(float DeltaSeconds);
	bool GroundHeight(const FVector& Point, float& OutZ) const;
	bool FitToGround(const FVector& XY, float Yaw, FVector& OutLocation, FRotator& OutRotation) const;
	bool IsLocallySimulated() const;
	FCarMoveState MakeState() const;
	void LogMovement(const TCHAR* Who);

	UFUNCTION()
	void OnRep_Move();

	UPROPERTY(ReplicatedUsing = OnRep_Move)
	FCarMoveState Move;

	UPROPERTY(ReplicatedUsing = OnRep_EngineDead)
	bool bEngineDead = false;

	UFUNCTION()
	void OnRep_EngineDead();

	/** Кто на каком месте (0 — водитель). Всегда NumSeats элементов. */
	UPROPERTY(Replicated)
	TArray<TObjectPtr<AHorrorCharacter>> Occupants;

	/** Земля и дорога — по ним едем, в них не «врезаемся». */
	UPROPERTY(Transient)
	TArray<TObjectPtr<AActor>> GroundActors;

	FVector2D DriverInput = FVector2D::ZeroVector;
	float Speed = 0.f;
	float Yaw = 0.f;
	float SendTimer = 0.f;
	float NextLogTime = 0.f;
	bool bHasRemoteTarget = false;
};
