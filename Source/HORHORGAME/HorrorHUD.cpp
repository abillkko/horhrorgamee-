#include "HorrorHUD.h"

#include "HorrorCharacter.h"
#include "SurvivalComponent.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/ExponentialHeightFog.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "TimerManager.h"
#include "UnrealClient.h"

void AHorrorHUD::BeginPlay()
{
	Super::BeginPlay();
	SetupFog();
	SetupAutoShot();
}

void AHorrorHUD::SetupAutoShot()
{
	// Тестовый режим: -AutoShot [-AutoShotYaw=90] [-AutoShotName=x]
	// Через 10 с делает скриншот в Saved/AutoShots и закрывает игру.
	const TCHAR* Cmd = FCommandLine::Get();
	if (!FParse::Param(Cmd, TEXT("AutoShot")))
	{
		return;
	}

	float Yaw = 0.f;
	const bool bHasYaw = FParse::Value(Cmd, TEXT("AutoShotYaw="), Yaw);
	FString Name = TEXT("autoshot");
	FParse::Value(Cmd, TEXT("AutoShotName="), Name);
	const FString Path = FPaths::ProjectSavedDir() / TEXT("AutoShots") / (Name + TEXT(".png"));

	FTimerHandle AimHandle, MoveHandle, ShotHandle, QuitHandle;

	// -AutoShotAt=x,y,z,yaw — перенести игрока в точку (см) и повернуть
	FString At;
	if (FParse::Value(Cmd, TEXT("AutoShotAt="), At, false))
	{
		TArray<FString> Parts;
		At.ParseIntoArray(Parts, TEXT(","));
		if (Parts.Num() >= 4)
		{
			const FVector Loc(FCString::Atof(*Parts[0]), FCString::Atof(*Parts[1]), FCString::Atof(*Parts[2]));
			const float AtYaw = FCString::Atof(*Parts[3]);
			GetWorldTimerManager().SetTimer(MoveHandle, [this, Loc, AtYaw]()
			{
				if (APlayerController* PC = GetOwningPlayerController())
				{
					if (APawn* Pawn = PC->GetPawn())
					{
						Pawn->SetActorLocation(Loc, false, nullptr, ETeleportType::TeleportPhysics);
					}
					PC->SetControlRotation(FRotator(-5.f, AtYaw, 0.f));
				}
			}, 6.f, false);
		}
	}

	if (bHasYaw)
	{
		GetWorldTimerManager().SetTimer(AimHandle, [this, Yaw]()
		{
			if (APlayerController* PC = GetOwningPlayerController())
			{
				FRotator Rot = PC->GetControlRotation();
				Rot.Yaw += Yaw;
				PC->SetControlRotation(Rot);
			}
		}, 8.f, false);
	}
	GetWorldTimerManager().SetTimer(ShotHandle, [Path]()
	{
		FScreenshotRequest::RequestScreenshot(Path, true, false);
	}, 10.f, false);
	GetWorldTimerManager().SetTimer(QuitHandle, [this]()
	{
		if (APlayerController* PC = GetOwningPlayerController())
		{
			PC->ConsoleCommand(TEXT("quit"));
		}
	}, 12.f, false);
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
