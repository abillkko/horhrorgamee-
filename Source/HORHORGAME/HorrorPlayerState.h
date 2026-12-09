#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerState.h"
#include "HorrorPlayerState.generated.h"

/** Состояние игрока, которое переживает его тело: цвет куртки и «забран ли скинволкером». */
UCLASS()
class HORHORGAME_API AHorrorPlayerState : public APlayerState
{
	GENERATED_BODY()

public:
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** Номер цвета куртки (0..3), раздаёт режим игры. */
	UPROPERTY(Replicated, BlueprintReadOnly, Category = "Horror")
	int32 ColorIndex = 0;

	UFUNCTION(BlueprintPure, Category = "Horror")
	bool IsTaken() const { return bTaken; }

	/** Сервер: скинволкер забрал игрока. */
	void SetTaken();

	static FLinearColor GetParkaColor(int32 Index);

protected:
	UPROPERTY(ReplicatedUsing = OnRep_Taken)
	bool bTaken = false;

	/** Живые больше не слышат забранного (мёртвые слышат всех). */
	UFUNCTION()
	void OnRep_Taken();
};
