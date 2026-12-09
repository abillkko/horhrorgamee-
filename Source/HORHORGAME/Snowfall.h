#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Snowfall.generated.h"

class UInstancedStaticMeshComponent;
class UMaterialInterface;

/**
 * Снегопад вокруг камеры локального игрока. Чисто визуальный эффект:
 * у каждого игрока свой, по сети не передаётся. Снежинки — маленькие кубики (PS1).
 */
UCLASS()
class HORHORGAME_API ASnowfall : public AActor
{
	GENERATED_BODY()

public:
	ASnowfall();

	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	UPROPERTY(EditAnywhere, Category = "Snow")
	int32 FlakeCount = 900;

	/** Половина ширины куба со снегом вокруг камеры, см. */
	UPROPERTY(EditAnywhere, Category = "Snow")
	float Radius = 2200.f;

	UPROPERTY(EditAnywhere, Category = "Snow")
	float Height = 1600.f;

	UPROPERTY(EditAnywhere, Category = "Snow")
	float FallSpeed = 160.f;

	UPROPERTY(EditAnywhere, Category = "Snow")
	FVector Wind = FVector(70.f, 30.f, 0.f);

	/** Размер снежинки (масштаб куба 1 м). */
	UPROPERTY(EditAnywhere, Category = "Snow")
	float FlakeScale = 0.07f;

	/** Материал снежинок (светящийся белый, задаётся скриптом сборки карты). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Snow")
	TObjectPtr<UMaterialInterface> FlakeMaterial;

	/** Ближе этого к камере снежинки прячутся, чтобы не закрывать экран, см. */
	UPROPERTY(EditAnywhere, Category = "Snow")
	float NearClip = 150.f;

protected:
	UPROPERTY(VisibleAnywhere, Category = "Snow")
	TObjectPtr<UInstancedStaticMeshComponent> Flakes;

private:
	TArray<FVector> Positions;
	TArray<float> Phases;
	TArray<FTransform> Transforms;
};
