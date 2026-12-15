#include "HorrorHUD.h"

#include "HorrorArt.h"
#include "HorrorCar.h"
#include "HorrorCharacter.h"
#include "HorrorGameInstance.h"
#include "HorrorGameState.h"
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
	// Measure the last few seconds of an automated shot, excluding startup.
	struct FShotSample { double Time = 0; uint64 Frame = 0; };
	const auto Sample = MakeShared<FShotSample>();
	FTimerHandle SampleHandle;
	GetWorldTimerManager().SetTimer(SampleHandle, [Sample]()
	{
		Sample->Time = FPlatformTime::Seconds();
		Sample->Frame = GFrameCounter;
	}, FMath::Max(.01f, ShotTime - 3.f), false);
	GetWorldTimerManager().SetTimer(FaceHandle, [Path, Sample]()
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
			FString Report = FString::Printf(TEXT("NetMode=%s\nMap=%s\nPlayers=%d\nInCar=%d\nSeat=%d\nPawnAt=%s\n"),
				Modes[FMath::Clamp(Mode, 0, 3)], W ? *W->GetMapName() : TEXT("?"), Players,
				Me && Me->IsInCar() ? 1 : 0, Me ? Me->GetCarSeat() : -1,
				Me ? *Me->GetActorLocation().ToString() : TEXT("-"));
			const double Seconds = FPlatformTime::Seconds() - Sample->Time;
			if (Sample->Time > 0 && Seconds > 0)
			{
				Report += FString::Printf(TEXT("AvgFPS=%.1f\nSeconds=%.2f\n"), (GFrameCounter - Sample->Frame) / Seconds, Seconds);
			}
			if (const AGameStateBase* GS = W ? W->GetGameState() : nullptr)
			{
				for (APlayerState* State : GS->PlayerArray)
				{
					if (const auto* Voice = Cast<AHorrorPlayerState>(State))
					{
						Report += FString::Printf(TEXT("Player%d Packets=%d Clips=%d Echoes=%d\n"),
							Voice->GetPlayerId(), Voice->ReceivedPackets, Voice->EchoCount(), Voice->HeardEchoes);
					}
				}
			}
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
	// Оставляем ближний план читаемым в свете фар.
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
		FogComp->SetFogDensity(0.048f);
		FogComp->SetFogHeightFalloff(0.05f);
		FogComp->SetStartDistance(380.f);
	}
}

// ================================================================ рисование

namespace
{
	const FLinearColor HudText(0.9f, 0.89f, 0.85f);
	const FLinearColor HudDim(0.62f, 0.65f, 0.7f);
	const FLinearColor HudRed(0.88f, 0.14f, 0.1f);
	const FLinearColor HudFire(1.f, 0.55f, 0.18f);
	const FLinearColor HudCold(0.55f, 0.78f, 1.f);
}

float AHorrorHUD::UI() const
{
	return FMath::Max(0.75f, Canvas->ClipY / 800.f);
}

UFont* AHorrorHUD::TextFont() const
{
	return GEngine ? GEngine->GetMediumFont() : nullptr;
}

FVector2D AHorrorHUD::Measure(const FString& Str, float Scale) const
{
	float W = 0.f, H = 0.f;
	const_cast<AHorrorHUD*>(this)->GetTextSize(Str, W, H, TextFont(), Scale);
	return FVector2D(W, H);
}

void AHorrorHUD::Text(const FString& Str, float X, float Y, const FLinearColor& Color, float Scale, bool bShadow)
{
	if (bShadow)
	{
		DrawText(Str, FLinearColor(0.f, 0.f, 0.f, 0.85f * Color.A), X + 2.f, Y + 2.f, TextFont(), Scale);
	}
	DrawText(Str, Color, X, Y, TextFont(), Scale);
}

void AHorrorHUD::TextCentered(const FString& Str, float Y, const FLinearColor& Color, float Scale)
{
	Text(Str, (Canvas->ClipX - Measure(Str, Scale).X) * 0.5f, Y, Color, Scale);
}

void AHorrorHUD::Panel(float X, float Y, float W, float H, float Alpha)
{
	DrawRect(FLinearColor(0.01f, 0.012f, 0.02f, Alpha), X, Y, W, H);
}

void AHorrorHUD::Bar(float X, float Y, float W, float H, float Alpha, const FLinearColor& Color, bool bPulse)
{
	DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.65f), X - 1.f, Y - 1.f, W + 2.f, H + 2.f);
	FLinearColor C = Color;
	if (bPulse)
	{
		C *= 0.65f + 0.35f * FMath::Abs(FMath::Sin(GetWorld()->GetTimeSeconds() * 5.f));
		C.A = 1.f;
	}
	DrawRect(C, X, Y, W * FMath::Clamp(Alpha, 0.f, 1.f), H);
	// Деления — шкала читается с одного взгляда
	for (int32 i = 1; i < 10; ++i)
	{
		DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.35f), X + W * i / 10.f, Y, 1.f, H);
	}
}

TArray<FString> AHorrorHUD::Wrap(const FString& Str, float MaxWidth, float Scale) const
{
	TArray<FString> Lines;
	TArray<FString> Paragraphs;
	Str.ParseIntoArray(Paragraphs, TEXT("\n"), false);
	for (const FString& Para : Paragraphs)
	{
		TArray<FString> Words;
		Para.ParseIntoArrayWS(Words);
		FString Line;
		for (const FString& Word : Words)
		{
			const FString Try = Line.IsEmpty() ? Word : Line + TEXT(" ") + Word;
			if (!Line.IsEmpty() && Measure(Try, Scale).X > MaxWidth)
			{
				Lines.Add(Line);
				Line = Word;
			}
			else
			{
				Line = Try;
			}
		}
		Lines.Add(Line);
	}
	return Lines;
}

// ================================================================ HUD

void AHorrorHUD::DrawHUD()
{
	Super::DrawHUD();
	if (!Canvas || UHorrorGameInstance::IsMenuWorld(GetWorld()))
	{
		return;
	}

	const APlayerController* PC = GetOwningPlayerController();
	const AHorrorPlayerState* MyState = PC ? PC->GetPlayerState<AHorrorPlayerState>() : nullptr;
	const AHorrorGameState* Story = GetWorld()->GetGameState<AHorrorGameState>();
	const float S = UI();

	if (Story && Story->IsEnding())
	{
		DrawSubtitles(Story);
		DrawEnding(Story);
		return;
	}

	if (MyState && MyState->IsTaken())
	{
		// Наблюдатель: видит, как играют остальные
		Panel(0.f, 0.f, Canvas->ClipX, 110.f * S, 0.6f);
		TextCentered(TEXT("Тебя забрал скинволкер"), 22.f * S, HudRed, 1.6f * S);
		TextCentered(TEXT("Теперь он ходит в твоём облике и говорит твоим голосом. Друзья тебя не слышат."), 66.f * S, HudDim, 1.f * S);
		DrawSubtitles(Story);
		return;
	}

	if (const ASkinwalker* Monster = Cast<ASkinwalker>(GetOwningPawn()))
	{
		DrawMonster(Monster, Story);
		DrawSubtitles(Story);
		return;
	}

	const AHorrorCharacter* Character = Cast<AHorrorCharacter>(GetOwningPawn());
	if (!Character || !Character->GetSurvival())
	{
		DrawSubtitles(Story);
		return;
	}
	DrawRifle(Character);

	if (MyState)
	{
		const FString Mic = MyState->MicFailed() ? TEXT("V  Нет микрофона") :
			(MyState->MicEnabled() ? (MyState->Speaking() ? TEXT("V  Говорите") : TEXT("V  Микрофон вкл.")) : TEXT("V  Микрофон выкл."));
		const FString Status = Mic + (MyState->EchoEnabled() ? TEXT("     B  Подражание вкл.") : TEXT("     B  Подражание выкл."));
		const FVector2D Size = Measure(Status, .78f * S);
		const float X = Canvas->ClipX - Size.X - 24.f * S;
		Panel(X - 9.f * S, 56.f * S, Size.X + 18.f * S, Size.Y + 12.f * S, .65f);
		Text(Status, X, 62.f * S, MyState->Speaking() ? HudFire : HudDim, .78f * S, false);
	}
	DrawObjective(Story);
	DrawMeters(Character);
	DrawStoryMeters(Character, Story);
	DrawPrompt(Character, Story);
	DrawSubtitles(Story);
	DrawChapterCard(Story);
	if (Character->HasBeam())
	{
		for (TActorIterator<ASkinwalker> It(GetWorld()); It; ++It)
		{
			if (!It->GetBeamTicks() || Character->GetDistanceTo(*It) > 2700.f) continue;
			const float Y = Canvas->ClipY*.57f;
			TextCentered(TEXT("Держите оба луча на нём"), Y, HudFire, S);
			Bar(Canvas->ClipX*.5f - 112.f*S, Y + 28.f*S, 224.f*S, 5.f*S, It->GetBeamTicks()/8.f, HudFire, false);
			break;
		}
	}

	switch (Character->GetSurvivorState())
	{
	case ESurvivorState::Dragged:
		DrawRect(FLinearColor(0.4f, 0.f, 0.f, 0.25f), 0.f, 0.f, Canvas->ClipX, Canvas->ClipY);
		TextCentered(TEXT("ТЕБЯ ТАЩАТ В ЛЕС"), Canvas->ClipY * 0.28f, HudRed, 2.f * S);
		TextCentered(TEXT("Кричи! Друзья могут отбить тебя — им нужно догнать его и нажать E"), Canvas->ClipY * 0.28f + 56.f * S, HudText, 1.1f * S);
		break;
	case ESurvivorState::Stunned:
		TextCentered(TEXT("Ты оглушён..."), Canvas->ClipY * 0.3f, FLinearColor(0.9f, 0.6f, 0.5f), 1.4f * S);
		TextCentered(TEXT("Товарищ может поднять тебя (E)"), Canvas->ClipY * 0.3f + 44.f * S, HudDim, 1.f * S);
		break;
	default:
		break;
	}

	// Подсказка по управлению в начале
	if (!Character->IsInCar() && GetWorld()->GetTimeSeconds() < 16.f && (!Story || Story->Stage == EStoryStage::Drive))
	{
		const FString Keys = TEXT("WASD — идти   Shift — бег   F — фонарик   E — действие   ЛКМ — выстрел   ПКМ — прицел   R — перезарядка");
		const FVector2D Size = Measure(Keys, 0.9f * S);
		Panel(Canvas->ClipX - Size.X - 32.f * S, 18.f * S, Size.X + 28.f * S, Size.Y + 12.f * S, 0.45f);
		Text(Keys, Canvas->ClipX - Size.X - 18.f * S, 24.f * S, HudDim, 0.9f * S, false);
	}
}

void AHorrorHUD::DrawChapterCard(const AHorrorGameState* Story)
{
	if (!Story)
	{
		return;
	}
	const float T = GetWorld()->GetTimeSeconds() - Story->StageChangedAt;
	const float Duration = 6.f;
	// В начале игры тоже показываем «Главу 1»
	const float SinceStart = GetWorld()->GetTimeSeconds() - 1.f;
	const float Show = Story->Stage == EStoryStage::Drive && Story->StageChangedAt < 0.f ? SinceStart : T;
	if (Show < 0.f || Show > Duration)
	{
		return;
	}
	const float Alpha = FMath::Clamp(FMath::Min(Show / 0.8f, (Duration - Show) / 1.2f), 0.f, 1.f);
	const float S = UI();
	const float Y = Canvas->ClipY * 0.3f;
	const FString Title = AHorrorGameState::GetChapterTitle(Story->Stage);
	const FVector2D Size = Measure(Title, 2.4f * S);
	DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.45f * Alpha), 0.f, Y - 30.f * S, Canvas->ClipX, Size.Y + 100.f * S);
	TextCentered(Title, Y, FLinearColor(HudText.R, HudText.G, HudText.B, Alpha), 2.4f * S);
	const float LineW = Size.X + 120.f * S;
	DrawRect(FLinearColor(HudRed.R, HudRed.G, HudRed.B, Alpha), (Canvas->ClipX - LineW) * 0.5f, Y + Size.Y + 10.f * S, LineW, 2.f * S);
	TextCentered(Story->GetObjective(), Y + Size.Y + 24.f * S, FLinearColor(HudDim.R, HudDim.G, HudDim.B, Alpha), 1.1f * S);
}

void AHorrorHUD::DrawObjective(const AHorrorGameState* Story)
{
	if (!Story)
	{
		return;
	}
	const float S = UI();
	const float X = 28.f * S;
	const float Y = 26.f * S;
	const float MaxW = 460.f * S;
	const FString Chapter = AHorrorGameState::GetChapterTitle(Story->Stage).ToUpper();
	const TArray<FString> Lines = Wrap(Story->GetObjective(), MaxW, 1.05f * S);
	const FString Detail = Story->GetObjectiveDetail();
	const TArray<FString> DetailLines = Detail.IsEmpty() ? TArray<FString>() : Wrap(Detail, MaxW, 0.85f * S);

	const float LineH = Measure(TEXT("Ag"), 1.05f * S).Y;
	const float DetailH = Measure(TEXT("Ag"), 0.85f * S).Y;
	const float H = 34.f * S + Lines.Num() * LineH + DetailLines.Num() * DetailH + 14.f * S;
	Panel(X - 14.f * S, Y - 10.f * S, MaxW + 28.f * S, H, 0.5f);
	DrawRect(HudRed, X - 14.f * S, Y - 10.f * S, 3.f * S, H);
	Text(Chapter, X, Y, HudRed, 0.8f * S, false);
	float LY = Y + 24.f * S;
	for (const FString& L : Lines)
	{
		Text(L, X, LY, HudText, 1.05f * S);
		LY += LineH;
	}
	LY += 4.f * S;
	for (const FString& L : DetailLines)
	{
		Text(L, X, LY, HudDim, 0.85f * S);
		LY += DetailH;
	}
}

void AHorrorHUD::DrawSubtitles(const AHorrorGameState* Story)
{
	if (!Story || Story->Subtitles.Num() == 0)
	{
		return;
	}
	const FStorySubtitle& Line = Story->Subtitles[0];
	if (Line.Shown < 0.f)
	{
		return;
	}
	const float S = UI();
	const float Age = GetWorld()->GetTimeSeconds() - Line.Shown;
	const float Alpha = FMath::Clamp(FMath::Min(Age / 0.25f, (Line.Duration - Age) / 0.4f + 1.f), 0.f, 1.f);
	const float Scale = 1.15f * S;
	const float MaxW = FMath::Min(1000.f * S, Canvas->ClipX - 80.f);
	const FString Speaker = Line.Speaker.IsEmpty() ? FString() : Line.Speaker + TEXT(":  ");
	const TArray<FString> Lines = Wrap(Speaker + Line.Text, MaxW, Scale);
	const float LineH = Measure(TEXT("Ag"), Scale).Y;
	float Y = Canvas->ClipY - 150.f * S - Lines.Num() * LineH;
	float Widest = 0.f;
	for (const FString& L : Lines)
	{
		Widest = FMath::Max(Widest, Measure(L, Scale).X);
	}
	Panel((Canvas->ClipX - Widest) * 0.5f - 18.f * S, Y - 8.f * S, Widest + 36.f * S, Lines.Num() * LineH + 16.f * S, 0.55f * Alpha);
	for (int32 i = 0; i < Lines.Num(); ++i)
	{
		const float X = (Canvas->ClipX - Measure(Lines[i], Scale).X) * 0.5f;
		if (i == 0 && !Speaker.IsEmpty() && Lines[0].StartsWith(Speaker))
		{
			// Имя говорящего — его цветом
			FLinearColor SC = Line.Color;
			SC.A = Alpha;
			Text(Speaker, X, Y, SC, Scale);
			Text(Lines[0].Mid(Speaker.Len()), X + Measure(Speaker, Scale).X, Y, FLinearColor(HudText.R, HudText.G, HudText.B, Alpha), Scale);
		}
		else
		{
			const FLinearColor C = Line.Speaker.IsEmpty() ? FLinearColor(0.82f, 0.85f, 0.9f, Alpha) : FLinearColor(HudText.R, HudText.G, HudText.B, Alpha);
			Text(Lines[i], X, Y, C, Scale);
		}
		Y += LineH;
	}
}

void AHorrorHUD::DrawCrosshair(bool bActive)
{
	const float S = UI();
	const float Size = (bActive ? 6.f : 4.f) * S;
	const FLinearColor C = bActive ? FLinearColor(1.f, 0.9f, 0.7f, 0.95f) : FLinearColor(1.f, 1.f, 1.f, 0.45f);
	DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.5f), Canvas->ClipX * 0.5f - Size * 0.5f - 1.f, Canvas->ClipY * 0.5f - Size * 0.5f - 1.f, Size + 2.f, Size + 2.f);
	DrawRect(C, Canvas->ClipX * 0.5f - Size * 0.5f, Canvas->ClipY * 0.5f - Size * 0.5f, Size, Size);
}

void AHorrorHUD::DrawRifle(const AHorrorCharacter* Character)
{
	if (!Character->HasRifle() || Character->IsInCar())
	{
		return;
	}
	const float S = UI();
	const float Aim = Character->GetAimAlpha();
	if (Aim > 0.6f && Character->IsRifleReady())
	{
		// Оптика: всё вокруг круга — чёрное, тонкая сетка и красная точка
		const float A = FMath::Clamp((Aim - 0.6f) / 0.3f, 0.f, 1.f);
		const float CX = Canvas->ClipX * 0.5f;
		const float CY = Canvas->ClipY * 0.5f;
		const float R = Canvas->ClipY * 0.46f;
		const FLinearColor Black(0.f, 0.f, 0.f, A);
		DrawRect(Black, 0.f, 0.f, Canvas->ClipX, CY - R);
		DrawRect(Black, 0.f, CY + R, Canvas->ClipX, Canvas->ClipY - CY - R + 1.f);
		const int32 Strips = FMath::Clamp(FMath::RoundToInt(R), 120, 600); // по полоске на пиксель — край круга гладкий
		const float H = 2.f * R / Strips;
		for (int32 i = 0; i < Strips; ++i)
		{
			const float Y = CY - R + i * H;
			const float Dy = (Y + H * 0.5f) - CY;
			const float Half = FMath::Sqrt(FMath::Max(0.f, R * R - Dy * Dy));
			DrawRect(Black, 0.f, Y, CX - Half, H + 0.5f);
			DrawRect(Black, CX + Half, Y, Canvas->ClipX - CX - Half, H + 0.5f);
		}
		const FLinearColor Line(0.f, 0.f, 0.f, 0.85f * A);
		DrawRect(Line, CX - R, CY - 1.f, R - 26.f * S, 2.f);
		DrawRect(Line, CX + 26.f * S, CY - 1.f, R - 26.f * S, 2.f);
		DrawRect(Line, CX - 1.f, CY + 26.f * S, 2.f, R - 26.f * S);
		DrawRect(Line, CX - 1.f, CY - R, 2.f, R - 26.f * S);
		DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.6f * A), CX - R, CY - 0.5f, 2.f * R, 1.f);
		DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.6f * A), CX - 0.5f, CY - R, 1.f, 2.f * R);
		DrawRect(FLinearColor(0.9f, 0.1f, 0.05f, A), CX - 2.f * S, CY - 2.f * S, 4.f * S, 4.f * S);
	}
	if (!Character->IsRifleReady())
	{
		return;
	}
	// Патроны: в магазине — значками, в запасе — числом
	const float W = 210.f * S;
	const float X = Canvas->ClipX - W - 24.f * S;
	const float Y = Canvas->ClipY - 96.f * S;
	Panel(X, Y, W, 72.f * S, 0.55f);
	Text(TEXT("Карабин"), X + 12.f * S, Y + 8.f * S, HudDim, 0.8f * S, false);
	for (int32 i = 0; i < AHorrorCharacter::MagazineSize; ++i)
	{
		const bool bLoaded = i < Character->GetAmmo();
		DrawRect(bLoaded ? FLinearColor(0.85f, 0.65f, 0.3f) : FLinearColor(1.f, 1.f, 1.f, 0.12f), X + 14.f * S + i * 16.f * S, Y + 34.f * S, 8.f * S, 26.f * S);
	}
	const FString Reserve = Character->IsReloading() ? TEXT("перезарядка…") : FString::Printf(TEXT("+%d"), Character->GetReserveAmmo());
	Text(Reserve, X + 104.f * S, Y + 36.f * S, Character->IsReloading() ? HudFire : (Character->GetReserveAmmo() == 0 ? HudRed : HudText), 0.95f * S, false);
	if (Character->GetAmmo() == 0 && Character->GetReserveAmmo() == 0)
	{
		TextCentered(TEXT("Патроны кончились — ищи ящики охотников (зелёный огонёк)"), Canvas->ClipY * 0.8f, HudRed, 0.95f * S);
	}
}

void AHorrorHUD::DrawMonster(const ASkinwalker* Monster, const AHorrorGameState* Story)
{
	const float S = UI();
	DrawRect(FLinearColor(0.25f, 0.f, 0.f, 0.12f), 0.f, 0.f, Canvas->ClipX, Canvas->ClipY);
	if (Monster->GetState() == ESkinwalkerState::Dying)
	{
		TextCentered(TEXT("ШКУРА ГОРИТ"), Canvas->ClipY * 0.3f, HudRed, 2.2f * S);
		return;
	}
	// Чутьё: видит людей сквозь лес — одиноких красным
	TArray<const AHorrorCharacter*> People;
	for (TActorIterator<AHorrorCharacter> It(GetWorld()); It; ++It)
	{
		if (!It->IsInCar() && It->GetSurvivorState() != ESurvivorState::Dragged)
		{
			People.Add(*It);
		}
	}
	for (const AHorrorCharacter* P : People)
	{
		const float Dist = Monster->GetDistanceTo(P);
		if (Dist > 9000.f)
		{
			continue;
		}
		float Nearest = 1.e9f;
		for (const AHorrorCharacter* O : People)
		{
			if (O != P) Nearest = FMath::Min(Nearest, P->GetDistanceTo(O));
		}
		const bool bAlone = Nearest > 2000.f;
		const FVector Screen = Project(P->GetActorLocation() + FVector(0.f, 0.f, 110.f));
		if (Screen.Z <= 0.f)
		{
			continue;
		}
		const float Pulse = 0.6f + 0.4f * FMath::Sin(GetWorld()->GetTimeSeconds() * (bAlone ? 7.f : 3.f));
		const FLinearColor C = bAlone ? FLinearColor(1.f, 0.15f, 0.1f, Pulse) : FLinearColor(0.8f, 0.7f, 0.6f, 0.45f);
		const float Size = (bAlone ? 9.f : 6.f) * S;
		DrawRect(C, Screen.X - Size * 0.5f, Screen.Y - Size * 0.5f, Size, Size);
		Text(FString::Printf(TEXT("%s%.0f м"), bAlone ? TEXT("один · ") : TEXT(""), Dist / 100.f), Screen.X + 8.f * S, Screen.Y - 9.f * S, C, 0.75f * S);
	}

	// Состояние и здоровье
	FString Form;
	switch (Monster->GetState())
	{
	case ESkinwalkerState::AnimalForm: Form = FString::Printf(TEXT("в шкуре зверя (%s)"), *HorrorArt::AnimalName(Monster->GetAnimalKind())); break;
	case ESkinwalkerState::Disguised: Form = TEXT("в облике забранного — подойди к ним как свой"); break;
	case ESkinwalkerState::Dragging: Form = TEXT("тащишь добычу — уноси подальше от остальных"); break;
	case ESkinwalkerState::Fleeing: Form = TEXT("ранен — уходи в темноту"); break;
	default: Form = TEXT("в своём облике"); break;
	}
	Panel(18.f * S, 18.f * S, 420.f * S, 92.f * S, 0.6f);
	Text(TEXT("ТЫ — СКИНВОЛКЕР"), 32.f * S, 26.f * S, HudRed, 1.1f * S, false);
	Text(Form, 32.f * S, 54.f * S, HudText, 0.8f * S, false);
	Bar(32.f * S, 84.f * S, 390.f * S, 8.f * S, Monster->GetHealthAlpha(), HudRed, Monster->GetHealthAlpha() < 0.3f);

	const float Hunt = Monster->GetHuntCountdown();
	if (Hunt > 0.f)
	{
		TextCentered(FString::Printf(TEXT("Хватать можно через %.0f с — пока пугай, подражай голосам, прячься"), Hunt), 22.f * S, HudDim, 0.9f * S);
	}
	TextCentered(TEXT("Огня боишься. Пули тебя только ранят. Отбившихся от группы можно утащить."), Canvas->ClipY - 92.f * S, HudDim, 0.8f * S);
	const FString Keys = FString::Printf(TEXT("ЛКМ — удар/схватить%s   Пробел — прыжок%s   F — зверь   G — чужой облик%s   Q — голос   R — вой   Shift — бег"),
		Monster->GetAttackCooldown() > 0.f ? TEXT(" …") : TEXT(""),
		Monster->GetPounceCooldown() >= 0.5f ? *FString::Printf(TEXT(" (%.0f)"), FMath::CeilToFloat(Monster->GetPounceCooldown())) : TEXT(""),
		Monster->HasStolenSkin() ? TEXT("") : TEXT(" (нет)"));
	const FVector2D Size = Measure(Keys, 0.82f * S);
	Panel((Canvas->ClipX - Size.X) * 0.5f - 12.f * S, Canvas->ClipY - 60.f * S, Size.X + 24.f * S, Size.Y + 12.f * S, 0.5f);
	TextCentered(Keys, Canvas->ClipY - 54.f * S, HudText, 0.82f * S);
}

void AHorrorHUD::DrawPrompt(const AHorrorCharacter* Character, const AHorrorGameState* Story)
{
	const AHorrorCharacter::FInteractPrompt Prompt = Character->GetInteractPrompt();
	if (Character->IsInCar())
	{
		const float Unit = UI();
		const bool bDriver = Character->GetCarSeat() == 0;
		const float Left = Canvas->ClipX - 258.f * Unit;
		const float Top = Canvas->ClipY - (bDriver ? 120.f : 64.f) * Unit;
		Panel(Left, Top, 240.f * Unit, Canvas->ClipY - Top - 20.f * Unit, 0.72f);
		auto Hint = [&](float Row, const FString& Key, const FString& Action)
		{
			const float Line = Top + (10.f + Row * 28.f) * Unit;
			Text(Key, Left + 14.f * Unit, Line, HudFire, 0.95f * Unit);
			Text(Action, Left + 83.f * Unit, Line, HudText, 0.95f * Unit);
		};
		if (bDriver)
		{
			Hint(0, TEXT("W / S"), TEXT("Газ / тормоз"));
			Hint(1, TEXT("A / D"), TEXT("Поворот"));
		}
		Hint(bDriver ? 2 : 0, TEXT("E"), TEXT("Выйти"));
		return;
	}
	DrawCrosshair(Prompt.IsSet() && Prompt.bEnabled);
	if (!Prompt.IsSet())
	{
		return;
	}
	const float S = UI();
	const float Scale = 1.1f * S;
	const float Y = Canvas->ClipY * 0.5f + 60.f * S;
	const FVector2D TextSize = Measure(Prompt.Text, Scale);
	if (!Prompt.bEnabled)
	{
		TextCentered(Prompt.Text, Y, FLinearColor(HudDim.R, HudDim.G, HudDim.B, 0.9f), 0.95f * S);
		return;
	}
	// [E] Текст   или   [Держи E] Текст
	const FString Key = Prompt.bHold ? TEXT("Держи E") : TEXT("E");
	const FVector2D KeySize = Measure(Key, 0.95f * S);
	const float KeyW = KeySize.X + 18.f * S;
	const float KeyH = TextSize.Y + 8.f * S;
	const float Total = KeyW + 12.f * S + TextSize.X;
	const float X = (Canvas->ClipX - Total) * 0.5f;
	Panel(X - 10.f * S, Y - 12.f * S, Total + 20.f * S, KeyH + 16.f * S, 0.78f);
	DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.6f), X - 2.f, Y - 6.f * S, KeyW + 4.f, KeyH + 4.f);
	DrawRect(FLinearColor(0.9f, 0.88f, 0.82f, 0.95f), X, Y - 4.f * S, KeyW, KeyH);
	Text(Key, X + 9.f * S, Y - 4.f * S + (KeyH - KeySize.Y) * 0.5f, FLinearColor(0.05f, 0.05f, 0.06f), 0.95f * S, false);
	Text(Prompt.Text, X + KeyW + 12.f * S, Y, HudText, Scale);

	// Шкала удержания: сжигание шкуры
	if (Prompt.bHold && Story && (Story->bBurning || Story->BurnProgress > 0.f))
	{
		Bar(X, Y + KeyH + 8.f * S, Total, 6.f * S, Story->BurnProgress, HudFire, Story->bBurning);
	}
}

void AHorrorHUD::DrawMeters(const AHorrorCharacter* Character)
{
	const USurvivalComponent* Survival = Character->GetSurvival();
	const float S = UI();
	const float X = 30.f * S;
	const float W = 268.f * S;
	const float H = 9.f * S;
	float Y = Canvas->ClipY - 92.f * S;

	const float Cold = Survival->GetColdAlpha();
	const float Sanity = Survival->GetSanity() / 100.f;
	Panel(X - 14.f * S, Y - 32.f * S, W + 28.f * S, 100.f * S, 0.68f);

	Text(FString::Printf(TEXT("Холод  %d%%"), FMath::RoundToInt(Cold * 100.f)), X, Y - 24.f * S, HudDim, 0.85f * S, false);
	if (Survival->bNearHeat)
	{
		const FString Warm = TEXT("тепло");
		Text(Warm, X + W - Measure(Warm, 0.85f * S).X, Y - 24.f * S, HudFire, 0.85f * S, false);
	}
	else if (Cold > 0.75f)
	{
		const FString Freeze = TEXT("замерзаешь!");
		Text(Freeze, X + W - Measure(Freeze, 0.85f * S).X, Y - 24.f * S, HudCold, 0.85f * S, false);
	}
	Bar(X, Y, W, H, Cold, HudCold, Cold > 0.75f && !Survival->bNearHeat);

	Y += 42.f * S;
	Text(FString::Printf(TEXT("Рассудок  %d%%"), FMath::RoundToInt(Sanity * 100.f)), X, Y - 24.f * S, HudDim, 0.85f * S, false);
	if (Sanity < 0.3f)
	{
		const FString Mad = TEXT("не верь глазам");
		Text(Mad, X + W - Measure(Mad, 0.85f * S).X, Y - 24.f * S, HudRed, 0.85f * S, false);
	}
	Bar(X, Y, W, H, Sanity, FLinearColor(0.8f, 0.28f, 0.3f), Sanity < 0.3f);
}

void AHorrorHUD::DrawStoryMeters(const AHorrorCharacter* Character, const AHorrorGameState* Story)
{
	const float S = UI();
	const float W = 250.f * S;
	const float X = Canvas->ClipX - W - 30.f * S;
	float Y = Canvas->ClipY - 60.f * S;

	// Что в руках
	FString Carry;
	if (Character->HasTorch()) Carry = TEXT("Факел — оно не подойдёт к тебе");
	else if (Character->IsCarryingLog()) Carry = TEXT("Полено — отнеси в печь");
	if (!Carry.IsEmpty())
	{
		const FVector2D Size = Measure(Carry, 0.95f * S);
		Panel(Canvas->ClipX - Size.X - 50.f * S, Y - 6.f * S, Size.X + 28.f * S, Size.Y + 12.f * S, 0.45f);
		Text(Carry, Canvas->ClipX - Size.X - 36.f * S, Y, HudFire, 0.95f * S, false);
		Y -= 50.f * S;
	}
	if (!Story)
	{
		return;
	}

	// Огонь в печи
	if (Story->bStoveLit && Story->Stage >= EStoryStage::Cabin)
	{
		const float Fuel = Story->FireFuel / AHorrorGameState::MaxFireFuel;
		const bool bLow = Story->FireFuel < 20.f;
		Panel(X - 14.f * S, Y - 32.f * S, W + 28.f * S, 52.f * S, 0.4f);
		Text(Story->IsFireBurning() ? TEXT("Огонь в печи") : TEXT("Огонь погас!"), X, Y - 24.f * S,
			Story->IsFireBurning() ? HudDim : HudRed, 0.85f * S, false);
		const FString Secs = FString::Printf(TEXT("%d с"), FMath::CeilToInt(Story->FireFuel));
		Text(Secs, X + W - Measure(Secs, 0.85f * S).X, Y - 24.f * S, bLow ? HudRed : HudFire, 0.85f * S, false);
		Bar(X, Y, W, 9.f * S, Fuel, HudFire, bLow);
		Y -= 70.f * S;
	}

	// До рассвета — крупно сверху
	if (Story->Stage == EStoryStage::Night)
	{
		const int32 Left = FMath::CeilToInt(Story->GetNightTimeLeft());
		const FString Timer = FString::Printf(TEXT("%d:%02d"), Left / 60, Left % 60);
		TextCentered(TEXT("ДО РАССВЕТА"), 22.f * S, HudDim, 0.8f * S);
		TextCentered(Timer, 44.f * S, HudText, 1.8f * S);
	}

	// Шкура горит — видят все
	if (Story->Stage == EStoryStage::Lair && (Story->bBurning || Story->BurnProgress > 0.f))
	{
		const float BW = 420.f * S;
		const float BX = (Canvas->ClipX - BW) * 0.5f;
		TextCentered(Story->bBurning ? TEXT("ШКУРА ГОРИТ") : TEXT("Огонь у шкуры погас — вернись и держи E"), 24.f * S,
			Story->bBurning ? HudFire : HudDim, 0.95f * S);
		Bar(BX, 56.f * S, BW, 10.f * S, Story->BurnProgress, HudFire, Story->bBurning);
	}
}

void AHorrorHUD::DrawEnding(const AHorrorGameState* Story)
{
	const float S = UI();
	const bool bWin = Story->Stage == EStoryStage::Victory;
	const float Since = GetWorld()->GetTimeSeconds() - Story->StageChangedAt;
	const float Alpha = FMath::Clamp(Since / 3.f, 0.f, 1.f);
	DrawRect(bWin ? FLinearColor(0.12f, 0.06f, 0.03f, 0.55f * Alpha) : FLinearColor(0.f, 0.f, 0.f, 0.75f * Alpha), 0.f, 0.f, Canvas->ClipX, Canvas->ClipY);

	float Y = Canvas->ClipY * 0.22f;
	const FLinearColor TitleColor = bWin ? FLinearColor(1.f, 0.78f, 0.5f, Alpha) : FLinearColor(HudRed.R, HudRed.G, HudRed.B, Alpha);
	TextCentered(bWin ? TEXT("РАССВЕТ") : TEXT("ЧЁРНЫЙ ПЕРЕВАЛ"), Y, TitleColor, 3.f * S);
	Y += 90.f * S;
	TextCentered(bWin ? TEXT("Первая шкура сгорела. Тот, кто носит шкуры, больше никого не позовёт.")
		: TEXT("Скинволкер забрал всех. Теперь он ждёт следующих — вашими голосами."),
		Y, FLinearColor(HudText.R, HudText.G, HudText.B, Alpha), 1.15f * S);
	Y += 70.f * S;

	// Кто выжил
	if (const AGameStateBase* GS = GetWorld()->GetGameState())
	{
		for (const APlayerState* PS : GS->PlayerArray)
		{
			const AHorrorPlayerState* HPS = Cast<AHorrorPlayerState>(PS);
			if (!HPS)
			{
				continue;
			}
			const FString Name = HorrorArt::ColorName(HPS->ColorIndex);
			const FString Fate = HPS->IsTaken() ? TEXT("забран") : (bWin ? TEXT("встретил рассвет") : TEXT("пропал"));
			FLinearColor Parka = AHorrorPlayerState::GetParkaColor(HPS->ColorIndex);
			Parka.A = Alpha;
			const FString Left = Name + TEXT("  —  ");
			const FVector2D LS = Measure(Left, 1.1f * S);
			const FVector2D RS = Measure(Fate, 1.1f * S);
			const float X = (Canvas->ClipX - LS.X - RS.X) * 0.5f;
			Text(Left, X, Y, Parka, 1.1f * S);
			Text(Fate, X + LS.X, Y, HPS->IsTaken() ? FLinearColor(HudRed.R, HudRed.G, HudRed.B, Alpha) : FLinearColor(HudText.R, HudText.G, HudText.B, Alpha), 1.1f * S);
			Y += 40.f * S;
		}
	}
	const int32 Left = FMath::CeilToInt(Story->GetRestartTimeLeft());
	TextCentered(FString::Printf(TEXT("Новая ночь через %d с"), Left), Canvas->ClipY * 0.9f, FLinearColor(HudDim.R, HudDim.G, HudDim.B, Alpha), 1.f * S);
}
