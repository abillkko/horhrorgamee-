#include "HorrorHUD.h"

#include "HorrorCharacter.h"
#include "SurvivalComponent.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/ExponentialHeightFog.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "EngineUtils.h"

void AHorrorHUD::BeginPlay()
{
	Super::BeginPlay();
	SetupFog();
}

void AHorrorHUD::SetupFog()
{
	// Густой туман — классика PS1-хорроров и скрывает дальность прорисовки.
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	AExponentialHeightFog* Fog = nullptr;
	for (TActorIterator<AExponentialHeightFog> It(World); It; ++It)
	{
		Fog = *It;
		break;
	}
	if (!Fog)
	{
		Fog = World->SpawnActor<AExponentialHeightFog>();
	}
	if (Fog && Fog->GetComponent())
	{
		UExponentialHeightFogComponent* FogComp = Fog->GetComponent();
		FogComp->SetFogDensity(0.08f);
		FogComp->SetFogHeightFalloff(0.05f);
		FogComp->SetStartDistance(0.f);
	}
}

void AHorrorHUD::DrawHUD()
{
	Super::DrawHUD();

	const AHorrorCharacter* Character = Cast<AHorrorCharacter>(GetOwningPawn());
	const USurvivalComponent* Survival = Character ? Character->GetSurvival() : nullptr;
	if (!Survival || !Canvas)
	{
		return;
	}

	const float X = 30.f;
	const float Y = Canvas->SizeY - 80.f;

	// «Холод» и «Рассудок» — юникод-коды, чтобы не зависеть от кодировки исходника
	DrawBar(X, Y, Survival->GetColdAlpha(), FLinearColor(0.5f, 0.75f, 1.f), TEXT("Холод"));
	DrawBar(X, Y + 30.f, Survival->GetSanity() / 100.f, FLinearColor(0.85f, 0.3f, 0.3f), TEXT("Рассудок"));
}

void AHorrorHUD::DrawBar(float X, float Y, float Alpha, const FLinearColor& Color, const FString& Label)
{
	const float Width = 200.f;
	const float Height = 12.f;

	DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.6f), X, Y, Width, Height);
	DrawRect(Color, X, Y, Width * FMath::Clamp(Alpha, 0.f, 1.f), Height);
	DrawText(Label, FLinearColor::White, X + Width + 10.f, Y - 3.f, GEngine ? GEngine->GetSmallFont() : nullptr);
}
