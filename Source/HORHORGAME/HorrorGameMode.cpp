#include "HorrorGameMode.h"

#include "HorrorCar.h"
#include "HorrorCharacter.h"
#include "HorrorGameInstance.h"
#include "HorrorPlayerController.h"
#include "HorrorHUD.h"
#include "HorrorPlayerState.h"
#include "InstancedProps.h"
#include "Skinwalker.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerController.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "TimerManager.h"

DEFINE_LOG_CATEGORY_STATIC(LogHorrorGame, Log, All);

AHorrorGameMode::AHorrorGameMode()
{
	DefaultPawnClass = AHorrorCharacter::StaticClass();
	HUDClass = AHorrorHUD::StaticClass();
	PlayerStateClass = AHorrorPlayerState::StaticClass();
	PlayerControllerClass = AHorrorPlayerController::StaticClass();
}

void AHorrorGameMode::PostLogin(APlayerController* NewPlayer)
{
	// Свободный цвет куртки: красная, синяя, жёлтая, зелёная
	if (AHorrorPlayerState* NewState = NewPlayer ? NewPlayer->GetPlayerState<AHorrorPlayerState>() : nullptr)
	{
		TSet<int32> Used;
		for (const APlayerState* PS : GameState->PlayerArray)
		{
			if (PS != NewState)
			{
				if (const AHorrorPlayerState* HPS = Cast<AHorrorPlayerState>(PS))
				{
					Used.Add(HPS->ColorIndex);
				}
			}
		}
		int32 Color = 0;
		while (Used.Contains(Color) && Color < 3)
		{
			++Color;
		}
		NewState->ColorIndex = Color;
	}
	Super::PostLogin(NewPlayer);
}

void AHorrorGameMode::StartPlay()
{
	Super::StartPlay();
	if (UHorrorGameInstance::IsMenuWorld(GetWorld()))
	{
		return; // карта — только фон для главного меню
	}
	const bool bTest = FString(FCommandLine::Get()).Contains(TEXT("-SkinwalkerTest"));
	const float Delay = bTest ? 3.f : SkinwalkerSpawnDelay;
	GetWorldTimerManager().SetTimer(SpawnTimer, this, &AHorrorGameMode::SpawnSkinwalker, Delay);
}

bool AHorrorGameMode::PlayerCanRestart_Implementation(APlayerController* Player)
{
	const AHorrorPlayerState* PS = Player ? Player->GetPlayerState<AHorrorPlayerState>() : nullptr;
	if (PS && PS->IsTaken())
	{
		return false; // забранные не возрождаются
	}
	return Super::PlayerCanRestart_Implementation(Player);
}

void AHorrorGameMode::RestartPlayer(AController* NewPlayer)
{
	Super::RestartPlayer(NewPlayer);
	// Начинаем в машине на дороге (в автотестах — снаружи, если не просили иначе)
	const TCHAR* Cmd = FCommandLine::Get();
	if (FParse::Param(Cmd, TEXT("AutoShot")) && !FParse::Param(Cmd, TEXT("StartInCar")))
	{
		return;
	}
	AHorrorCharacter* Character = NewPlayer ? Cast<AHorrorCharacter>(NewPlayer->GetPawn()) : nullptr;
	if (FParse::Param(Cmd, TEXT("CarTestClientDrives")) && Character && Character->IsLocallyControlled())
	{
		return; // тест: хост снаружи, за руль садится подключившийся
	}
	if (Character && !Character->IsInCar())
	{
		for (TActorIterator<AHorrorCar> It(GetWorld()); It; ++It)
		{
			if (It->Enter(Character, true) != INDEX_NONE)
			{
				break;
			}
		}
	}
}

bool AHorrorGameMode::FindGround(const FVector& Near, FVector& OutLocation) const
{
	const FVector Start = Near + FVector(0.f, 0.f, 20000.f);
	const FVector End = Near - FVector(0.f, 0.f, 20000.f);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(SkinwalkerSpawn), true);
	for (TActorIterator<AInstancedProps> It(GetWorld()); It; ++It)
	{
		Params.AddIgnoredActor(*It); // ёлки и камни не мешают найти землю
	}
	TArray<FHitResult> Hits;
	GetWorld()->LineTraceMultiByChannel(Hits, Start, End, ECC_WorldStatic, Params);
	for (const FHitResult& Hit : Hits)
	{
		// Пропускаем ёлки, камни, машину и дома — нужна сама земля или дорога
		const UStaticMeshComponent* Comp = Cast<UStaticMeshComponent>(Hit.GetComponent());
		const FString MeshName = Comp && Comp->GetStaticMesh() ? Comp->GetStaticMesh()->GetName() : FString();
		const bool bGround = MeshName.Contains(TEXT("Terrain")) || MeshName.Contains(TEXT("Road"));
		if (bGround && Hit.ImpactNormal.Z > 0.6f)
		{
			// Место должно быть свободно — не внутри ёлки или камня
			const FVector Spot = Hit.Location + FVector(0.f, 0.f, 140.f);
			const FCollisionShape Capsule = FCollisionShape::MakeCapsule(60.f, 125.f);
			if (!GetWorld()->OverlapBlockingTestByChannel(Spot, FQuat::Identity, ECC_Pawn, Capsule))
			{
				OutLocation = Spot;
				return true;
			}
			return false;
		}
	}
	return false;
}

void AHorrorGameMode::SpawnSkinwalker()
{
	if (TActorIterator<ASkinwalker>(GetWorld()))
	{
		return; // уже есть
	}

	const APawn* Anchor = nullptr;
	for (const APlayerState* PS : GameState->PlayerArray)
	{
		if (PS && PS->GetPawn())
		{
			Anchor = PS->GetPawn();
			break;
		}
	}
	if (!Anchor)
	{
		GetWorldTimerManager().SetTimer(SpawnTimer, this, &AHorrorGameMode::SpawnSkinwalker, 2.f);
		return;
	}

	FString TestMode;
	const bool bTest = FString(FCommandLine::Get()).Contains(TEXT("-SkinwalkerTest"));
	FParse::Value(FCommandLine::Get(), TEXT("SkinwalkerTest="), TestMode);
	const bool bTestDisguise = TestMode.Equals(TEXT("disguise"), ESearchCase::IgnoreCase);

	FVector Location = FVector::ZeroVector;
	bool bFound = false;
	if (bTest)
	{
		// Прямо перед игроком
		const FVector Forward = Anchor->GetActorForwardVector().GetSafeNormal2D();
		for (int32 Try = 0; Try < 12 && !bFound; ++Try)
		{
			const FVector Dir = Forward.RotateAngleAxis((Try % 2 ? 1.f : -1.f) * Try * 12.f, FVector::UpVector);
			bFound = FindGround(Anchor->GetActorLocation() + Dir * (bTestDisguise ? 700.f : 1500.f), Location);
		}
	}
	for (int32 Try = 0; Try < 40 && !bFound; ++Try)
	{
		// Где-то в лесу, в 60–100 м от игроков
		const FVector Dir = FRotator(0.f, FMath::FRandRange(0.f, 360.f), 0.f).Vector();
		FVector Candidate = Anchor->GetActorLocation() + Dir * FMath::FRandRange(6000.f, 10000.f);
		if (FMath::Abs(Candidate.X) < 15000.f && FMath::Abs(Candidate.Y) < 15000.f)
		{
			bFound = FindGround(Candidate, Location);
		}
	}
	if (!bFound)
	{
		Location = Anchor->GetActorLocation() + FVector(6000.f, 0.f, 500.f);
	}

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;
	const FRotator Facing = (Anchor->GetActorLocation() - Location).GetSafeNormal2D().Rotation();
	ASkinwalker* Skinwalker = GetWorld()->SpawnActor<ASkinwalker>(ASkinwalker::StaticClass(), Location, Facing, Params);
	if (Skinwalker && bTest)
	{
		if (bTestDisguise)
		{
			Skinwalker->StartDisguisedAs(1);
			Skinwalker->AllowHuntAfter(1000.f);
		}
		else
		{
			Skinwalker->AllowHuntAfter(1.f);
		}
	}
	UE_LOG(LogHorrorGame, Display, TEXT("Skinwalker spawn %s (test=%d)"), *Location.ToCompactString(), bTest ? 1 : 0);
}

void AHorrorGameMode::PlayerTaken(AHorrorCharacter* Victim)
{
	if (!Victim)
	{
		return;
	}
	if (AHorrorPlayerState* PS = Victim->GetPlayerState<AHorrorPlayerState>())
	{
		PS->SetTaken();
	}
	Victim->DetachFromActor(FDetachmentTransformRules::KeepWorldTransform);
	if (APlayerController* PC = Cast<APlayerController>(Victim->GetController()))
	{
		// Забранный летает невидимым наблюдателем
		PC->UnPossess();
		PC->ChangeState(NAME_Spectating);
		PC->ClientGotoState(NAME_Spectating);
	}
	Victim->Destroy();
	UE_LOG(LogHorrorGame, Display, TEXT("Player taken"));
	CheckAllTaken();
}

void AHorrorGameMode::CheckAllTaken()
{
	for (const APlayerState* PS : GameState->PlayerArray)
	{
		const AHorrorPlayerState* HPS = Cast<AHorrorPlayerState>(PS);
		if (HPS && !HPS->IsTaken())
		{
			return;
		}
	}
	UE_LOG(LogHorrorGame, Display, TEXT("Everyone is taken, restarting in %.0fs"), RestartDelay);
	GetWorldTimerManager().SetTimer(RestartTimer, [this]()
	{
		GetWorld()->ServerTravel(TEXT("?Restart"), false);
	}, RestartDelay, false);
}
