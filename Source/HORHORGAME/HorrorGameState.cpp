#include "HorrorGameState.h"

#include "Components/ExponentialHeightFogComponent.h"
#include "Components/LightComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Net/UnrealNetwork.h"

AHorrorGameState::AHorrorGameState()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickInterval = 0.05f;
}

void AHorrorGameState::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AHorrorGameState, Stage);
	DOREPLIFETIME(AHorrorGameState, NotesFound);
	DOREPLIFETIME(AHorrorGameState, NotesTotal);
	DOREPLIFETIME(AHorrorGameState, NotesMask);
	DOREPLIFETIME(AHorrorGameState, bStoveLit);
	DOREPLIFETIME(AHorrorGameState, bJournalRead);
	DOREPLIFETIME(AHorrorGameState, FireFuel);
	DOREPLIFETIME(AHorrorGameState, NightEndTime);
	DOREPLIFETIME(AHorrorGameState, NightDuration);
	DOREPLIFETIME(AHorrorGameState, BurnProgress);
	DOREPLIFETIME(AHorrorGameState, bBurning);
	DOREPLIFETIME(AHorrorGameState, TorchHolder);
	DOREPLIFETIME(AHorrorGameState, EndTime);
	DOREPLIFETIME(AHorrorGameState, RestartDelay);
}

float AHorrorGameState::GetNightTimeLeft() const
{
	return FMath::Max(0.f, NightEndTime - GetServerWorldTimeSeconds());
}

float AHorrorGameState::GetRestartTimeLeft() const
{
	return FMath::Max(0.f, EndTime + RestartDelay - GetServerWorldTimeSeconds());
}

void AHorrorGameState::SetStage(EStoryStage NewStage)
{
	if (Stage == NewStage)
	{
		return;
	}
	Stage = NewStage;
	if (IsEnding())
	{
		EndTime = GetServerWorldTimeSeconds();
	}
	OnRep_Stage();
}

void AHorrorGameState::OnRep_Stage()
{
	StageChangedAt = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.f;
	if (Stage != EStoryStage::Drive)
	{
		HorrorArt::PlaySfx(this, ESfx::Stinger, FVector::ZeroVector, true, 0.7f);
	}
}

FString AHorrorGameState::GetChapterTitle(EStoryStage InStage)
{
	switch (InStage)
	{
	case EStoryStage::Drive: return TEXT("Глава 1. Перевал");
	case EStoryStage::Town: return TEXT("Глава 2. Пустой посёлок");
	case EStoryStage::FindCabin: return TEXT("Глава 3. Фонари");
	case EStoryStage::Cabin: return TEXT("Глава 4. Хижина");
	case EStoryStage::Night: return TEXT("Глава 5. Долгая ночь");
	case EStoryStage::Lair: return TEXT("Глава 6. Логово");
	case EStoryStage::Victory: return TEXT("Рассвет");
	case EStoryStage::Lost: return TEXT("Чёрный Перевал");
	}
	return FString();
}

FString AHorrorGameState::GetObjective() const
{
	switch (Stage)
	{
	case EStoryStage::Drive: return TEXT("Доехать до посёлка Чёрный Перевал");
	case EStoryStage::Town: return TEXT("Найти записки деда у домов");
	case EStoryStage::FindCabin: return TEXT("Найти хижину деда в лесу — иди по фонарям");
	case EStoryStage::Cabin:
		if (!bStoveLit && !bJournalRead) return TEXT("Растопить печь и прочитать дневник деда");
		return bStoveLit ? TEXT("Прочитать дневник деда на столе") : TEXT("Растопить печь");
	case EStoryStage::Night: return TEXT("Дожить до рассвета. Не дай огню погаснуть");
	case EStoryStage::Lair:
		return TorchHolder ? TEXT("Отнести факел в логово (по костям на шестах) и сжечь шкуру")
			: TEXT("Взять факел из печи в хижине");
	case EStoryStage::Victory: return TEXT("Вы дожили до рассвета");
	case EStoryStage::Lost: return TEXT("Скинволкер забрал всех");
	}
	return FString();
}

FString AHorrorGameState::GetObjectiveDetail() const
{
	switch (Stage)
	{
	case EStoryStage::Drive: return TEXT("За рулём: W/S — газ и тормоз, A/D — руль");
	case EStoryStage::Town: return FString::Printf(TEXT("Записки: %d / %d"), NotesFound, NotesTotal);
	case EStoryStage::FindCabin: return TEXT("Не идите на голос. Два луча фонарей на звере сорвут его маскировку.");
	case EStoryStage::Night:
	{
		const int32 Left = FMath::CeilToInt(GetNightTimeLeft());
		return FString::Printf(TEXT("До рассвета %d:%02d · дрова — в поленнице у крыльца"), Left / 60, Left % 60);
	}
	case EStoryStage::Lair:
		return bBurning || BurnProgress > 0.f ? FString::Printf(TEXT("Шкура горит: %d%%"), FMath::RoundToInt(BurnProgress * 100.f))
			: TEXT("Огонь отпугивает его. Зверь, что не боится человека, — не зверь");
	default: return FString();
	}
}

void AHorrorGameState::MulticastSubtitle_Implementation(const FString& Speaker, const FString& Text, float Duration, FLinearColor Color)
{
	if (GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	FStorySubtitle& Line = Subtitles.AddDefaulted_GetRef();
	Line.Speaker = Speaker;
	Line.Text = Text;
	Line.Duration = Duration;
	Line.Color = Color;
	if (Subtitles.Num() > 8)
	{
		Subtitles.RemoveAt(0);
	}
	if (Speaker == TEXT("Рация"))
	{
		HorrorArt::PlaySfx(this, ESfx::Radio, FVector::ZeroVector, true, 0.35f);
	}
}

void AHorrorGameState::MulticastSfx_Implementation(ESfx Sfx, FVector_NetQuantize Location, bool b2D, float Volume, float Range)
{
	// Вариант звука — от места: у всех игроков прозвучит один и тот же крик
	const int32 Variant = FMath::Abs(FMath::RoundToInt(Location.X) / 7 + FMath::RoundToInt(Location.Y) / 13);
	HorrorArt::PlaySfx(this, Sfx, Location, b2D, Volume, Range, 1.f, Variant);
}

void AHorrorGameState::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	// Очередь субтитров: показываем по одной, старые убираем
	const float Now = GetWorld()->GetTimeSeconds();
	if (Subtitles.Num() > 0)
	{
		FStorySubtitle& Front = Subtitles[0];
		if (Front.Shown < 0.f)
		{
			Front.Shown = Now;
		}
		// Если строк много — листаем быстрее
		const float Duration = Subtitles.Num() > 3 ? Front.Duration * 0.6f : Front.Duration;
		if (Now - Front.Shown > Duration)
		{
			Subtitles.RemoveAt(0);
		}
	}
	UpdateDawn(DeltaSeconds);
}

void AHorrorGameState::UpdateDawn(float DeltaSeconds)
{
	if (!bLightsFound)
	{
		bLightsFound = true;
		for (TActorIterator<ADirectionalLight> It(GetWorld()); It; ++It)
		{
			Moon = *It;
			if (const ULightComponent* Light = It->GetLightComponent())
			{
				MoonNightColor = Light->GetLightColor();
				MoonNightIntensity = Light->Intensity;
			}
			break;
		}
		for (TActorIterator<AExponentialHeightFog> It(GetWorld()); It; ++It)
		{
			Fog = *It;
			break;
		}
	}
	const float Want = Stage == EStoryStage::Victory ? 1.f : (Stage == EStoryStage::Lair ? 0.45f : 0.f);
	if (FMath::IsNearlyEqual(DawnAlpha, Want, 0.001f))
	{
		return;
	}
	DawnAlpha = FMath::FInterpConstantTo(DawnAlpha, Want, DeltaSeconds, 0.05f);
	if (Moon.IsValid())
	{
		if (ULightComponent* Light = Moon->GetLightComponent())
		{
			const FLinearColor Dawn(1.f, 0.62f, 0.45f);
			Light->SetLightColor(FMath::Lerp(MoonNightColor, Dawn, DawnAlpha));
			Light->SetIntensity(FMath::Lerp(MoonNightIntensity, MoonNightIntensity * 2.5f, DawnAlpha));
		}
	}
	if (Fog.IsValid() && Fog->GetComponent())
	{
		Fog->GetComponent()->SetFogInscatteringColor(FMath::Lerp(FLinearColor(0.02f, 0.025f, 0.04f),
			FLinearColor(0.35f, 0.22f, 0.2f), DawnAlpha));
	}
}
