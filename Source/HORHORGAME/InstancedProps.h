#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "InstancedProps.generated.h"

class UHierarchicalInstancedStaticMeshComponent;
class UStaticMesh;

/**
 * Много копий одной модели (ели, камни) одним актором.
 * Расстановку заполняет скрипт сборки карты (ArtSource/Unreal/build_map.py).
 */
UCLASS()
class HORHORGAME_API AInstancedProps : public AActor
{
	GENERATED_BODY()

public:
	AInstancedProps();

	virtual void OnConstruction(const FTransform& Transform) override;

	/** Пересоздать копии из InstanceTransforms. */
	UFUNCTION(BlueprintCallable, CallInEditor, Category = "Props")
	void Rebuild();

	/** Убрать копии в радиусе (поляна под хижину или логово). Возвращает, сколько убрано. */
	int32 RemoveInstancesNear(const FVector& Center, float Radius);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Props")
	TObjectPtr<UStaticMesh> Mesh;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Props")
	TArray<FTransform> InstanceTransforms;

protected:
	UPROPERTY(VisibleAnywhere, Category = "Props")
	TObjectPtr<UHierarchicalInstancedStaticMeshComponent> Instances;
};
