#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "HorrorHUD.generated.h"

class AHorrorCharacter;
class AHorrorGameState;

/**
 * HUD без ассетов (Canvas): заставки глав, задача, субтитры, подсказка действия,
 * холод/рассудок, огонь в печи, таймер ночи, концовки. Плюс локальная настройка тумана.
 */
UCLASS()
class HORHORGAME_API AHorrorHUD : public AHUD
{
	GENERATED_BODY()

public:
	virtual void BeginPlay() override;
	virtual void DrawHUD() override;

private:
	// --- блоки экрана
	void DrawChapterCard(const AHorrorGameState* Story);
	void DrawObjective(const AHorrorGameState* Story);
	void DrawSubtitles(const AHorrorGameState* Story);
	void DrawPrompt(const AHorrorCharacter* Character, const AHorrorGameState* Story);
	void DrawMeters(const AHorrorCharacter* Character);
	void DrawStoryMeters(const AHorrorCharacter* Character, const AHorrorGameState* Story);
	void DrawEnding(const AHorrorGameState* Story);
	void DrawCrosshair(bool bActive);
	void DrawRifle(const AHorrorCharacter* Character);
	void DrawMonster(const class ASkinwalker* Monster, const AHorrorGameState* Story);

	// --- рисование
	float UI() const;
	UFont* TextFont() const;
	FVector2D Measure(const FString& Text, float Scale) const;
	void Text(const FString& Str, float X, float Y, const FLinearColor& Color, float Scale, bool bShadow = true);
	void TextCentered(const FString& Str, float Y, const FLinearColor& Color, float Scale);
	void Panel(float X, float Y, float W, float H, float Alpha = 0.55f);
	void Bar(float X, float Y, float W, float H, float Alpha, const FLinearColor& Color, bool bPulse = false);
	TArray<FString> Wrap(const FString& Str, float MaxWidth, float Scale) const;

	void SetupFog();
	void SetupAutoShot();
};
