#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "HorrorHUD.generated.h"

/** Простой HUD без ассетов: полоски холода и рассудка. Плюс локальная настройка тумана. */
UCLASS()
class HORHORGAME_API AHorrorHUD : public AHUD
{
	GENERATED_BODY()

public:
	virtual void BeginPlay() override;
	virtual void DrawHUD() override;

private:
	void DrawBar(float X, float Y, float Alpha, const FLinearColor& Color, const FString& Label);
	void DrawCentered(const FString& Text, float Y, const FLinearColor& Color, float Scale);
	void SetupFog();
	void SetupAutoShot();
};
