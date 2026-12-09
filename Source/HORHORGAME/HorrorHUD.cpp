#include "HorrorHUD.h"

#include "HorrorCar.h"
#include "HorrorCharacter.h"
#include "HorrorGameInstance.h"
#include "HorrorPlayerState.h"
#include "Skinwalker.h"
#include "SurvivalComponent.h"
#include "GameFramework/GameStateBase.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/ExponentialHeightFog.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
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

static APlayerController* AutoShotPC()
{
	UWorld* World = GEngine && GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
	return World ? World->GetFirstPlayerController() : nullptr;
}

void AHorrorHUD::SetupAutoShot()
{
	// Тестовый режим: -AutoShot [-AutoShotYaw=90] [-AutoShotName=x]
	// Через 10 с делает скриншот в Saved/AutoShots и закрывает игру.
	const TCHAR* Cmd = FCommandLine::Get();
	// Таймеры живут в GameInstance и переживают перезапуск карты — ставим их один раз на процесс
	static bool bScheduled = false;
	if (!FParse::Param(Cmd, TEXT("AutoShot")) || bScheduled)
	{
		return;
	}
	bScheduled = true;

	float Yaw = 0.f;
	const bool bHasYaw = FParse::Value(Cmd, TEXT("AutoShotYaw="), Yaw);
	FString Name = TEXT("autoshot");
	FParse::Value(Cmd, TEXT("AutoShotName="), Name);
	float ShotTime = 10.f;
	FParse::Value(Cmd, TEXT("AutoShotTime="), ShotTime);
	const FString Path = FPaths::ProjectSavedDir() / TEXT("AutoShots") / (Name + TEXT(".png"));

	FTimerHandle AimHandle, MoveHandle, ShotHandle, FaceHandle, QuitHandle;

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
			GetWorldTimerManager().SetTimer(MoveHandle, [Loc, AtYaw]()
			{
				if (APlayerController* PC = AutoShotPC())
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
		GetWorldTimerManager().SetTimer(AimHandle, [Yaw]()
		{
			if (APlayerController* PC = AutoShotPC())
			{
				FRotator Rot = PC->GetControlRotation();
				Rot.Yaw += Yaw;
				PC->SetControlRotation(Rot);
			}
		}, 8.f, false);
	}
	// -AutoShotFaceSkinwalker — перед снимком повернуться к скинволкеру
	// -AutoShotFaceCar — к машине
	const bool bFace = FParse::Param(Cmd, TEXT("AutoShotFaceSkinwalker"));
	const bool bFaceCar = FParse::Param(Cmd, TEXT("AutoShotFaceCar"));
	GetWorldTimerManager().SetTimer(ShotHandle, [bFace, bFaceCar]()
	{
		APlayerController* PC = AutoShotPC();
		if (!PC || !PC->GetPawn())
		{
			return;
		}
		const FVector From = PC->GetPawn()->GetPawnViewLocation();
		if (bFace)
		{
			if (TActorIterator<ASkinwalker> It(PC->GetWorld()); It)
			{
				PC->SetControlRotation((It->GetActorLocation() - From).Rotation());
			}
		}
		if (bFaceCar)
		{
			if (TActorIterator<AHorrorCar> It(PC->GetWorld()); It)
			{
				PC->SetControlRotation((It->GetActorLocation() + FVector(0.f, 0.f, 80.f) - From).Rotation());
			}
		}
	}, FMath::Max(ShotTime - 0.4f, 0.1f), false);
	GetWorldTimerManager().SetTimer(FaceHandle, [Path]()
	{
		FScreenshotRequest::RequestScreenshot(Path, true, false);
		// Рядом со снимком — короткий отчёт (в Shipping нет логов)
		if (APlayerController* PC = AutoShotPC())
		{
			const UWorld* W = PC->GetWorld();
			const AHorrorCharacter* Me = Cast<AHorrorCharacter>(PC->GetPawn());
			const TCHAR* Modes[] = { TEXT("Standalone"), TEXT("DedicatedServer"), TEXT("ListenServer"), TEXT("Client") };
			const int32 Mode = W ? static_cast<int32>(W->GetNetMode()) : 0;
			int32 Players = 0;
			if (const AGameStateBase* GS = W ? W->GetGameState() : nullptr)
			{
				Players = GS->PlayerArray.Num();
			}
			const FString Report = FString::Printf(TEXT("NetMode=%s\nMap=%s\nPlayers=%d\nInCar=%d\nSeat=%d\nPawnAt=%s\n"),
				Modes[FMath::Clamp(Mode, 0, 3)], W ? *W->GetMapName() : TEXT("?"), Players,
				Me && Me->IsInCar() ? 1 : 0, Me ? Me->GetCarSeat() : -1,
				Me ? *Me->GetActorLocation().ToString() : TEXT("-"));
			FFileHelper::SaveStringToFile(Report, *FPaths::ChangeExtension(Path, TEXT("txt")));
		}
	}, ShotTime, false);
	GetWorldTimerManager().SetTimer(QuitHandle, []()
	{
		if (APlayerController* PC = AutoShotPC())
		{
			PC->ConsoleCommand(TEXT("quit"));
		}
	}, ShotTime + 2.f, false);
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

void AHorrorHUD::DrawCentered(const FString& Text, float Y, const FLinearColor& Color, float Scale)
{
	UFont* Font = GEngine ? GEngine->GetMediumFont() : nullptr;
	float W = 0.f, H = 0.f;
	GetTextSize(Text, W, H, Font, Scale);
	DrawText(Text, FLinearColor(0.f, 0.f, 0.f, 0.8f), (Canvas->SizeX - W) * 0.5f + 2.f, Y + 2.f, Font, Scale);
	DrawText(Text, Color, (Canvas->SizeX - W) * 0.5f, Y, Font, Scale);
}

void AHorrorHUD::DrawHUD()
{
	Super::DrawHUD();
	if (!Canvas || UHorrorGameInstance::IsMenuWorld(GetWorld()))
	{
		return;
	}

	const APlayerController* PC = GetOwningPlayerController();
	const AHorrorPlayerState* MyState = PC ? PC->GetPlayerState<AHorrorPlayerState>() : nullptr;

	// Забрали всех — конец
	bool bAnyoneLeft = false;
	if (const AGameStateBase* GS = GetWorld()->GetGameState())
	{
		for (const APlayerState* PS : GS->PlayerArray)
		{
			const AHorrorPlayerState* HPS = Cast<AHorrorPlayerState>(PS);
			bAnyoneLeft |= HPS && !HPS->IsTaken();
		}
	}
	if (!bAnyoneLeft && MyState)
	{
		DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.6f), 0.f, 0.f, Canvas->SizeX, Canvas->SizeY);
		DrawCentered(TEXT("СКИНВОЛКЕР ЗАБРАЛ ВСЕХ"), Canvas->SizeY * 0.4f, FLinearColor(0.85f, 0.1f, 0.1f), 2.f);
		DrawCentered(TEXT("Перезапуск..."), Canvas->SizeY * 0.4f + 60.f, FLinearColor::White, 1.f);
		return;
	}
	if (MyState && MyState->IsTaken())
	{
		DrawCentered(TEXT("Тебя забрал скинволкер"), Canvas->SizeY * 0.15f, FLinearColor(0.85f, 0.1f, 0.1f), 1.6f);
		DrawCentered(TEXT("Теперь он ходит в твоём облике. Друзья тебя не слышат."), Canvas->SizeY * 0.15f + 45.f,
			FLinearColor(0.8f, 0.8f, 0.8f), 1.f);
		return;
	}

	const AHorrorCharacter* Character = Cast<AHorrorCharacter>(GetOwningPawn());
	const USurvivalComponent* Survival = Character ? Character->GetSurvival() : nullptr;
	if (!Survival)
	{
		return;
	}

	const float X = 30.f;
	const float Y = Canvas->SizeY - 80.f;
	DrawBar(X, Y, Survival->GetColdAlpha(), FLinearColor(0.5f, 0.75f, 1.f), TEXT("Холод"));
	DrawBar(X, Y + 30.f, Survival->GetSanity() / 100.f, FLinearColor(0.85f, 0.3f, 0.3f), TEXT("Рассудок"));

	switch (Character->GetSurvivorState())
	{
	case ESurvivorState::Dragged:
		DrawCentered(TEXT("Тебя тащат в лес! Зови на помощь!"), Canvas->SizeY * 0.3f, FLinearColor(0.95f, 0.15f, 0.1f), 1.5f);
		break;
	case ESurvivorState::Stunned:
		DrawCentered(TEXT("Ты оглушён..."), Canvas->SizeY * 0.3f, FLinearColor(0.9f, 0.6f, 0.5f), 1.3f);
		break;
	default:
		break;
	}

	const FString Hint = Character->GetInteractHint();
	if (!Hint.IsEmpty())
	{
		DrawCentered(Hint, Canvas->SizeY * 0.62f, FLinearColor(1.f, 0.95f, 0.8f), 1.2f);
	}

	// Подсказка по управлению в первые секунды
	if (GetWorld()->GetTimeSeconds() < 25.f)
	{
		DrawText(TEXT("WASD — идти, Shift — бег, F — фонарик, E — действие, Esc — меню"), FLinearColor(1.f, 1.f, 1.f, 0.8f),
			30.f, 30.f, GEngine ? GEngine->GetSmallFont() : nullptr);
	}
}

void AHorrorHUD::DrawBar(float X, float Y, float Alpha, const FLinearColor& Color, const FString& Label)
{
	const float Width = 200.f;
	const float Height = 12.f;

	DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.6f), X, Y, Width, Height);
	DrawRect(Color, X, Y, Width * FMath::Clamp(Alpha, 0.f, 1.f), Height);
	DrawText(Label, FLinearColor::White, X + Width + 10.f, Y - 3.f, GEngine ? GEngine->GetSmallFont() : nullptr);
}
