#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "SurvivalComponent.generated.h"

/**
 * Шкалы выживания игрока: холод и рассудок (галлюцинации).
 * Считаются на сервере и реплицируются всем клиентам.
 *   Cold:   0 = тепло, 100 = замерзаешь насмерть
 *   Sanity: 100 = в своём уме, 0 = сильные галлюцинации
 */
UCLASS(ClassGroup = (Horror), meta = (BlueprintSpawnableComponent))
class HORHORGAME_API USurvivalComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	USurvivalComponent();

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UFUNCTION(BlueprintPure, Category = "Survival")
	float GetCold() const { return Cold; }

	UFUNCTION(BlueprintPure, Category = "Survival")
	float GetSanity() const { return Sanity; }

	/** 0..1 — насколько сильно игрок замёрз. */
	UFUNCTION(BlueprintPure, Category = "Survival")
	float GetColdAlpha() const { return Cold / 100.f; }

	/** 0..1 — насколько сильны галлюцинации (1 - рассудок). */
	UFUNCTION(BlueprintPure, Category = "Survival")
	float GetHallucinationAlpha() const { return 1.f - Sanity / 100.f; }

	/** Рядом тепло: бочка с огнём, натопленная хижина, факел. Считает сервер. */
	UPROPERTY(Replicated, BlueprintReadOnly, Category = "Survival")
	bool bNearHeat = false;

	/** Холод в секунду на улице (≈ 6–7 минут от тепла до сильного мороза). */
	UPROPERTY(EditAnywhere, Category = "Survival|Cold")
	float ColdGainPerSecond = 0.25f;

	/** Сколько холода уходит в секунду у тепла. */
	UPROPERTY(EditAnywhere, Category = "Survival|Cold")
	float WarmUpPerSecond = 5.f;

	/** Сколько рассудка теряется в секунду, когда игрок один. */
	UPROPERTY(EditAnywhere, Category = "Survival|Sanity")
	float SanityLossAlonePerSecond = 0.8f;

	/** Сколько рассудка восстанавливается в секунду рядом с другими игроками. */
	UPROPERTY(EditAnywhere, Category = "Survival|Sanity")
	float SanityRegenTogetherPerSecond = 0.5f;

	/** Ближе этого расстояния (см) к другому игроку — «не один». */
	UPROPERTY(EditAnywhere, Category = "Survival|Sanity")
	float CompanionRadius = 1500.f;

	UFUNCTION(BlueprintCallable, Category = "Survival")
	void AddSanity(float Delta);

	UFUNCTION(BlueprintCallable, Category = "Survival")
	void AddCold(float Delta);

private:
	UPROPERTY(Replicated)
	float Cold = 0.f;

	UPROPERTY(Replicated)
	float Sanity = 100.f;

	bool IsAnyCompanionNearby() const;
};
