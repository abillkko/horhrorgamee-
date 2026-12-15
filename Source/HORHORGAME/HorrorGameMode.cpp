#include "HorrorGameMode.h"
#include "Kismet/GameplayStatics.h"

#include "HorrorCar.h"
#include "HorrorCharacter.h"
#include "HorrorGameInstance.h"
#include "HorrorGameState.h"
#include "HorrorPlayerController.h"
#include "HorrorHUD.h"
#include "HorrorPlayerState.h"
#include "InstancedProps.h"
#include "Skinwalker.h"
#include "StoryActors.h"
#include "StoryText.h"
#include "WildAnimal.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "TimerManager.h"

DEFINE_LOG_CATEGORY_STATIC(LogHorrorGame, Log, All);

namespace
{
	constexpr float PlayArea = 58000.f;     // карта 1.28 км; дальше — горы по краю
	constexpr float TownRadius = 3500.f;    // въехали в посёлок

	FString MeshNameOf(const UPrimitiveComponent* Comp)
	{
		const UStaticMeshComponent* SM = Cast<UStaticMeshComponent>(Comp);
		return SM && SM->GetStaticMesh() ? SM->GetStaticMesh()->GetName() : FString();
	}
}

AHorrorGameMode::AHorrorGameMode()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickInterval = 0.1f;
	DefaultPawnClass = AHorrorCharacter::StaticClass();
	HUDClass = AHorrorHUD::StaticClass();
	PlayerStateClass = AHorrorPlayerState::StaticClass();
	PlayerControllerClass = AHorrorPlayerController::StaticClass();
	GameStateClass = AHorrorGameState::StaticClass();
}

AHorrorGameState* AHorrorGameMode::GetStory() const
{
	return GetGameState<AHorrorGameState>();
}

ASkinwalker* AHorrorGameMode::GetSkinwalker() const
{
	for (TActorIterator<ASkinwalker> It(GetWorld()); It; ++It)
	{
		if (It->GetState() != ESkinwalkerState::Dying)
		{
			return *It;
		}
	}
	return nullptr;
}

TArray<AHorrorCharacter*> AHorrorGameMode::GetLivingPlayers() const
{
	TArray<AHorrorCharacter*> Result;
	for (TActorIterator<AHorrorCharacter> It(GetWorld()); It; ++It)
	{
		if (IsValid(*It) && It->GetSurvivorState() != ESurvivorState::Dragged)
		{
			Result.Add(*It);
		}
	}
	return Result;
}

FString AHorrorGameMode::NameOf(const AHorrorCharacter* Who) const
{
	return Who ? HorrorArt::ColorName(Who->GetColorIndex()) : FString(TEXT("Кто-то"));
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

	SetupStory();
	if (bStoryReady)
	{
		FString TestStage;
		if (FParse::Value(FCommandLine::Get(), TEXT("StoryStage="), TestStage))
		{
			GetWorldTimerManager().SetTimer(TestTimer, this, &AHorrorGameMode::ApplyTestStage, 1.5f);
		}
		else
		{
			GetWorldTimerManager().SetTimer(IntroTimer, [this]() { Say(StoryText::RadioIntro()); }, 4.f, false);
		}
	}
}

FString AHorrorGameMode::InitNewPlayer(APlayerController* NewPlayerController, const FUniqueNetIdRepl& UniqueId,
	const FString& Options, const FString& Portal)
{
	const FString Result = Super::InitNewPlayer(NewPlayerController, UniqueId, Options, Portal);
	// Кто-то пришёл играть за скинволкера (?Monster=1). Чудовище одно — второй будет человеком.
	// Для автотестов: -PlayMonster — первый вошедший играет за чудовище
	const bool bWants = UGameplayStatics::HasOption(Options, TEXT("Monster"))
		|| (FParse::Param(FCommandLine::Get(), TEXT("PlayMonster")) && GameState && GameState->PlayerArray.Num() <= 1);
	AHorrorPlayerState* PS = NewPlayerController ? NewPlayerController->GetPlayerState<AHorrorPlayerState>() : nullptr;
	if (bWants && PS && !UHorrorGameInstance::IsMenuWorld(GetWorld()))
	{
		bool bTaken = false;
		for (const APlayerState* Other : GameState->PlayerArray)
		{
			const AHorrorPlayerState* HPS = Cast<AHorrorPlayerState>(Other);
			bTaken |= HPS && HPS != PS && HPS->IsMonster();
		}
		PS->bMonster = !bTaken;
		UE_LOG(LogHorrorGame, Display, TEXT("Player wants to be the skinwalker: %s"), bTaken ? TEXT("already taken") : TEXT("yes"));
	}
	return Result;
}

bool AHorrorGameMode::PlayerCanRestart_Implementation(APlayerController* Player)
{
	const AHorrorPlayerState* PS = Player ? Player->GetPlayerState<AHorrorPlayerState>() : nullptr;
	if (PS && PS->IsTaken())
	{
		return false; // забранные не возрождаются
	}
	if (PS && PS->IsMonster() && bMonsterSpawned && !Player->GetPawn())
	{
		return false; // чудовище сгорело — второй жизни нет
	}
	return Super::PlayerCanRestart_Implementation(Player);
}

void AHorrorGameMode::RestartPlayer(AController* NewPlayer)
{
	const AHorrorPlayerState* MonsterState = NewPlayer ? NewPlayer->GetPlayerState<AHorrorPlayerState>() : nullptr;
	if (MonsterState && MonsterState->IsMonster() && !UHorrorGameInstance::IsMenuWorld(GetWorld()))
	{
		SpawnMonsterPlayer(Cast<APlayerController>(NewPlayer));
		return;
	}
	Super::RestartPlayer(NewPlayer);
	// Начинаем в машине на дороге (в автотестах — снаружи, если не просили иначе)
	const TCHAR* Cmd = FCommandLine::Get();
	if (FParse::Param(Cmd, TEXT("AutoShot")) && !FParse::Param(Cmd, TEXT("StartInCar")))
	{
		return;
	}
	const AHorrorGameState* Story = GetStory();
	if (Story && Story->Stage != EStoryStage::Drive)
	{
		return; // подключился посреди игры — машина уже без бензина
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

// ================================================================ земля

bool AHorrorGameMode::GroundAt(const FVector2D& XY, float& OutZ, bool* bOutRoad) const
{
	const FVector Start(XY.X, XY.Y, 30000.f);
	const FVector End(XY.X, XY.Y, -30000.f);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(StoryGround), true);
	for (TActorIterator<AInstancedProps> It(GetWorld()); It; ++It)
	{
		Params.AddIgnoredActor(*It);
	}
	TArray<FHitResult> Hits;
	GetWorld()->LineTraceMultiByChannel(Hits, Start, End, ECC_WorldStatic, Params);
	for (const FHitResult& Hit : Hits)
	{
		const FString Name = MeshNameOf(Hit.GetComponent());
		const bool bRoad = Name.Contains(TEXT("Road"));
		if (bRoad || Name.Contains(TEXT("Terrain")))
		{
			OutZ = Hit.ImpactPoint.Z;
			if (bOutRoad)
			{
				*bOutRoad = bRoad;
			}
			return Hit.ImpactNormal.Z > 0.55f;
		}
	}
	return false;
}

bool AHorrorGameMode::FindGround(const FVector& Near, FVector& OutLocation) const
{
	float Z = 0.f;
	if (!GroundAt(FVector2D(Near), Z))
	{
		return false;
	}
	// Место должно быть свободно — не внутри ёлки или камня
	const FVector Spot(Near.X, Near.Y, Z + 140.f);
	const FCollisionShape Capsule = FCollisionShape::MakeCapsule(60.f, 125.f);
	if (GetWorld()->OverlapBlockingTestByChannel(Spot, FQuat::Identity, ECC_Pawn, Capsule))
	{
		return false;
	}
	OutLocation = Spot;
	return true;
}

bool AHorrorGameMode::IsFarFromHouses(const FVector& Point, float Distance) const
{
	for (const AActor* House : Houses)
	{
		if (House && FVector::Dist2D(House->GetActorLocation(), Point) < Distance)
		{
			return false;
		}
	}
	return true;
}

// ================================================================ подготовка

void AHorrorGameMode::SetupStory()
{
	if (!GetStory())
	{
		UE_LOG(LogHorrorGame, Warning, TEXT("No HorrorGameState — story disabled"));
		return;
	}
	for (TActorIterator<AHorrorCar> It(GetWorld()); It; ++It)
	{
		CarStart = It->GetActorLocation();
		break;
	}
	// Дома посёлка — по имени модели
	for (TActorIterator<AStaticMeshActor> It(GetWorld()); It; ++It)
	{
		if (MeshNameOf(It->GetStaticMeshComponent()).Contains(TEXT("House")))
		{
			Houses.Add(*It);
		}
	}
	if (Houses.Num() > 0)
	{
		TownCenter = FVector::ZeroVector;
		for (const AActor* House : Houses)
		{
			TownCenter += House->GetActorLocation();
		}
		TownCenter /= Houses.Num();
	}
	else
	{
		TownCenter = FVector(14000.f, 0.f, 0.f);
	}
	float Z = 0.f;
	if (GroundAt(FVector2D(TownCenter), Z))
	{
		TownCenter.Z = Z;
	}
	UE_LOG(LogHorrorGame, Display, TEXT("Story: %d houses, town at %s, car at %s"), Houses.Num(),
		*TownCenter.ToCompactString(), *CarStart.ToCompactString());

	if (!PlaceCabin())
	{
		UE_LOG(LogHorrorGame, Warning, TEXT("Story: no place for the cabin"));
		return;
	}
	PlaceNotes();
	SpawnAnimals();
	PlaceAmmo();

	// Две бочки с огнём посреди посёлка — погреться
	for (int32 k = 0; k < 2; ++k)
	{
		const FVector Dir = FRotator(0.f, 40.f + k * 170.f, 0.f).Vector();
		FVector Spot;
		for (int32 Try = 0; Try < 8; ++Try)
		{
			if (FindGround(TownCenter + Dir.RotateAngleAxis(Try * 35.f, FVector::UpVector) * (500.f + Try * 120.f), Spot))
			{
				SpawnProp((int32)EPropKind::BarrelFire, Spot - FVector(0.f, 0.f, 140.f), FRotator::ZeroRotator);
				break;
			}
		}
	}
	bStoryReady = true;
	TuneSkinwalker();
}

bool AHorrorGameMode::PlaceCabin()
{
	// Ищем ровную поляну в 55–90 м от посёлка, подальше от дороги и домов
	FVector Best = FVector::ZeroVector;
	float BestScore = TNumericLimits<float>::Max();
	float BestFloor = 0.f;
	float BestYaw = 0.f;
	const FVector AwayFromCar = (TownCenter - CarStart).GetSafeNormal2D();
	FRandomStream Rand(FMath::Rand());
	for (int32 Try = 0; Try < 90; ++Try)
	{
		const float Angle = Rand.FRandRange(0.f, 360.f);
		const FVector Dir = FRotator(0.f, Angle, 0.f).Vector();
		const FVector Center = TownCenter + Dir * Rand.FRandRange(5500.f, 9000.f);
		if (FMath::Abs(Center.X) > PlayArea - 1500.f || FMath::Abs(Center.Y) > PlayArea - 1500.f || !IsFarFromHouses(Center, 3000.f))
		{
			continue;
		}
		const float Yaw = (TownCenter - Center).GetSafeNormal2D().Rotation().Yaw; // дверь (+X) смотрит на посёлок
		const FTransform T(FRotator(0.f, Yaw, 0.f), Center);
		float MinZ = TNumericLimits<float>::Max();
		float MaxZ = -TNumericLimits<float>::Max();
		bool bOk = true;
		for (int32 ix = -1; ix <= 1 && bOk; ++ix)
		{
			for (int32 iy = -1; iy <= 1 && bOk; ++iy)
			{
				float Z = 0.f;
				bool bRoad = false;
				const FVector P = T.TransformPosition(FVector(ix * 360.f, iy * 300.f, 0.f));
				bOk = GroundAt(FVector2D(P), Z, &bRoad) && !bRoad;
				MinZ = FMath::Min(MinZ, Z);
				MaxZ = FMath::Max(MaxZ, Z);
			}
		}
		// Дорога не ближе 12 м
		for (int32 k = 0; k < 12 && bOk; ++k)
		{
			float Z = 0.f;
			bool bRoad = false;
			const FVector P = Center + FRotator(0.f, k * 30.f, 0.f).Vector() * 1200.f;
			GroundAt(FVector2D(P), Z, &bRoad);
			bOk = !bRoad;
		}
		if (!bOk || MaxZ - MinZ > 220.f)
		{
			continue;
		}
		// Ровнее и в стороне от машины (чтобы не видно было с дороги) — лучше
		const float Score = (MaxZ - MinZ) - FVector::DotProduct(Dir, AwayFromCar) * 40.f;
		if (Score < BestScore)
		{
			BestScore = Score;
			Best = Center;
			BestFloor = MaxZ + 5.f;
			BestYaw = Yaw;
		}
	}
	if (BestScore == TNumericLimits<float>::Max())
	{
		return false;
	}
	const FTransform T(FRotator(0.f, BestYaw, 0.f), FVector(Best.X, Best.Y, BestFloor));
	float DoorGround = BestFloor;
	GroundAt(FVector2D(T.TransformPosition(FVector(480.f, 0.f, 0.f))), DoorGround);

	Cabin = GetWorld()->SpawnActorDeferred<ACabin>(ACabin::StaticClass(), T, nullptr, nullptr,
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	Cabin->SetPorchDrop(BestFloor - DoorGround);
	Cabin->FinishSpawning(T);

	const FRotator Rot(0.f, BestYaw, 0.f);
	Stove = SpawnInteractable((int32)EInteractKind::Stove, 0, T.TransformPosition(ACabin::StoveSpot()), Rot);
	SpawnInteractable((int32)EInteractKind::Journal, 0, T.TransformPosition(ACabin::JournalSpot()), Rot);
	FVector Pile = T.TransformPosition(ACabin::WoodpileSpot());
	float PileZ = Pile.Z;
	if (GroundAt(FVector2D(Pile), PileZ))
	{
		Pile.Z = PileZ;
	}
	SpawnInteractable((int32)EInteractKind::Woodpile, 0, Pile, Rot + FRotator(0.f, 90.f, 0.f));
	UE_LOG(LogHorrorGame, Display, TEXT("Story: cabin at %s yaw %.0f (%.0f m from town, unevenness %.0f cm)"),
		*T.GetLocation().ToCompactString(), BestYaw, FVector::Dist2D(Best, TownCenter) / 100.f, BestScore);
	return true;
}

void AHorrorGameMode::PlaceNotes()
{
	// Три дома, разбросанные по посёлку: самый дальний от машины, потом самые далёкие от уже выбранных
	TArray<AActor*> Chosen;
	TArray<AActor*> Pool(Houses);
	const int32 Count = FMath::Min(StoryText::NumNotes(), FMath::Max(Pool.Num(), 1));
	while (Chosen.Num() < Count && Pool.Num() > 0)
	{
		AActor* Pick = nullptr;
		float BestDist = -1.f;
		for (AActor* House : Pool)
		{
			float D = TNumericLimits<float>::Max();
			for (const AActor* C : Chosen)
			{
				D = FMath::Min(D, FVector::Dist2D(C->GetActorLocation(), House->GetActorLocation()));
			}
			if (Chosen.Num() == 0)
			{
				D = -FVector::Dist2D(House->GetActorLocation(), TownCenter); // первый — ближе к центру
			}
			if (D > BestDist || !Pick)
			{
				BestDist = D;
				Pick = House;
			}
		}
		Chosen.Add(Pick);
		Pool.Remove(Pick);
	}
	int32 Placed = 0;
	for (int32 i = 0; i < Count; ++i)
	{
		const FVector HouseLoc = Chosen.IsValidIndex(i) ? Chosen[i]->GetActorLocation() : TownCenter + FRotator(0.f, i * 120.f, 0.f).Vector() * 900.f;
		FVector Dir = (TownCenter - HouseLoc).GetSafeNormal2D();
		if (Dir.IsNearlyZero())
		{
			Dir = FVector::ForwardVector;
		}
		for (int32 Try = 0; Try < 10; ++Try)
		{
			const FVector D = Dir.RotateAngleAxis((Try % 2 ? 1.f : -1.f) * Try * 15.f, FVector::UpVector);
			FVector Spot;
			if (FindGround(HouseLoc + D * (480.f + Try * 40.f), Spot))
			{
				SpawnInteractable((int32)EInteractKind::Note, Placed++, Spot - FVector(0.f, 0.f, 140.f), (-D).Rotation());
				break;
			}
		}
	}
	GetStory()->NotesTotal = FMath::Max(Placed, 1);
	UE_LOG(LogHorrorGame, Display, TEXT("Story: %d notes placed"), Placed);
}

void AHorrorGameMode::PlaceLanterns()
{
	if (bLanternsPlaced || !Cabin)
	{
		return;
	}
	bLanternsPlaced = true;
	const FVector Door = Cabin->GetActorTransform().TransformPosition(FVector(700.f, 0.f, 0.f));
	const FVector From = TownCenter + (Door - TownCenter).GetSafeNormal2D() * 2200.f;
	const float Length = FVector::Dist2D(From, Door);
	const int32 Count = FMath::Max(2, FMath::CeilToInt(Length / 1900.f));
	const FVector Side = FVector::CrossProduct((Door - From).GetSafeNormal2D(), FVector::UpVector);
	for (int32 i = 0; i <= Count; ++i)
	{
		const FVector P = FMath::Lerp(From, Door, float(i) / Count) + Side * ((i % 2) ? 230.f : -230.f);
		float Z = 0.f;
		if (GroundAt(FVector2D(P), Z))
		{
			SpawnProp((int32)EPropKind::Lantern, FVector(P.X, P.Y, Z - 5.f), (-Side * ((i % 2) ? 1.f : -1.f)).Rotation());
		}
	}
	// A small family by the lanterns. One animal will not run.
	if (ASkinwalker* S = GetSkinwalker())
	{
		for (int32 i = 0; i < 12; ++i)
		{
			FVector Spot;
			const FVector P = FMath::Lerp(From, Door, .32f + i*.033f) + Side*(i%2 ? 290.f : -290.f);
			if (!FindGround(P, Spot)) continue;
			if (!S->WaitOnTrail(Spot, (From - Door).GetSafeNormal2D())) break;
			for (int32 j = 0; j < 6; ++j)
			{
				FVector Ground;
				const FVector Delta = FRotator(0, 60.f*j, 0).Vector() * (390.f + j*42.f);
				if (!FindGround(P + Delta, Ground)) continue;
				Ground.Z += HorrorArt::AnimalCapsuleHalfHeight(EAnimalKind::Deer) - 110.f;
				const FTransform Transform(FRotator(0, j*97.f, 0), Ground);
				if (AWildAnimal* A = GetWorld()->SpawnActorDeferred<AWildAnimal>(AWildAnimal::StaticClass(),
					Transform, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn))
				{
					A->InitKind(EAnimalKind::Deer, j%3);
					A->FinishSpawning(Transform);
				}
			}
			break;
		}
	}
	UE_LOG(LogHorrorGame, Display, TEXT("Story: %d lanterns to the cabin"), Count + 1);
}

void AHorrorGameMode::PlaceLair()
{
	if (bLairPlaced || !Cabin)
	{
		return;
	}
	// За хижиной, дальше от посёлка, на ровном месте
	const FVector CabinLoc = Cabin->GetActorLocation();
	const FVector Back = -Cabin->GetActorForwardVector();
	FVector Best = CabinLoc + Back * 8000.f;
	float BestScore = TNumericLimits<float>::Max();
	for (int32 Try = 0; Try < 60; ++Try)
	{
		const FVector Dir = Back.RotateAngleAxis(FMath::FRandRange(-75.f, 75.f), FVector::UpVector);
		const FVector P = CabinLoc + Dir * FMath::FRandRange(7000.f, 10000.f);
		if (FMath::Abs(P.X) > PlayArea - 1200.f || FMath::Abs(P.Y) > PlayArea - 1200.f || !IsFarFromHouses(P, 4000.f))
		{
			continue;
		}
		float MinZ = TNumericLimits<float>::Max(), MaxZ = -TNumericLimits<float>::Max();
		bool bOk = true;
		for (int32 k = 0; k < 7 && bOk; ++k)
		{
			float Z = 0.f;
			bool bRoad = false;
			const FVector S = k == 0 ? P : P + FRotator(0.f, k * 60.f, 0.f).Vector() * 450.f;
			bOk = GroundAt(FVector2D(S), Z, &bRoad) && !bRoad;
			MinZ = FMath::Min(MinZ, Z);
			MaxZ = FMath::Max(MaxZ, Z);
		}
		if (bOk && MaxZ - MinZ < BestScore)
		{
			BestScore = MaxZ - MinZ;
			Best = FVector(P.X, P.Y, MinZ);
		}
	}
	float Z = Best.Z;
	GroundAt(FVector2D(Best), Z);
	LairLocation = FVector(Best.X, Best.Y, Z);
	const FRotator Facing = (CabinLoc - LairLocation).GetSafeNormal2D().Rotation();
	SpawnProp((int32)EPropKind::Lair, LairLocation, Facing);
	Hide = SpawnInteractable((int32)EInteractKind::Hide, 0, LairLocation, Facing);

	// Кости на шестах — тропа от хижины к логову
	const FVector From = CabinLoc + (LairLocation - CabinLoc).GetSafeNormal2D() * 900.f;
	const float Length = FVector::Dist2D(From, LairLocation);
	const int32 Count = FMath::Max(2, FMath::CeilToInt(Length / 1700.f));
	const FVector Side = FVector::CrossProduct((LairLocation - From).GetSafeNormal2D(), FVector::UpVector);
	for (int32 i = 0; i < Count; ++i)
	{
		const FVector P = FMath::Lerp(From, LairLocation, float(i) / Count) + Side * ((i % 2) ? 200.f : -200.f);
		float TZ = 0.f;
		if (GroundAt(FVector2D(P), TZ))
		{
			SpawnProp((int32)EPropKind::BoneTotem, FVector(P.X, P.Y, TZ - 10.f), (LairLocation - P).GetSafeNormal2D().Rotation());
		}
	}
	bLairPlaced = true;
	UE_LOG(LogHorrorGame, Display, TEXT("Story: lair at %s, %.0f m from the cabin"), *LairLocation.ToCompactString(),
		FVector::Dist2D(LairLocation, CabinLoc) / 100.f);
}

void AHorrorGameMode::SpawnAnimals()
{
	struct FGroup
	{
		EAnimalKind Kind;
		int32 Groups;
		int32 PerGroup;
		float MinDist; // от посёлка и машины
	};
	const FGroup Plan[] = {
		{ EAnimalKind::Deer, 14, 6, 2400.f },
		{ EAnimalKind::Rabbit, 18, 1, 2500.f },
		{ EAnimalKind::Fox, 8, 1, 3000.f },
		{ EAnimalKind::Elk, 6, 1, 4500.f },
		{ EAnimalKind::Wolf, 3, 3, 6000.f },
	};
	const bool bTest = FParse::Param(FCommandLine::Get(), TEXT("AnimalTest"));
	FVector TestAnchor = CarStart;
	int32 Spawned = 0, DeerCount = 0;
	for (const FGroup& G : Plan)
	{
		for (int32 g = 0; g < G.Groups; ++g)
		{
			FVector GroupCenter = FVector::ZeroVector;
			bool bFound = false;
			for (int32 Try = 0; Try < 40 && !bFound; ++Try)
			{
				FVector P = bTest
					? TestAnchor + FRotator(0.f, FMath::FRandRange(0.f, 360.f), 0.f).Vector() * FMath::FRandRange(900.f, 2500.f)
					: FVector(FMath::FRandRange(-PlayArea, PlayArea), FMath::FRandRange(-PlayArea, PlayArea), 0.f);
				if (!bTest && G.Kind == EAnimalKind::Deer && g < 4 && Try < 28)
				{
					// Road centreline from Blender, in centimetres with Y inverted.
					const float X = -11100.f + 5450.f * g + FMath::FRandRange(-500.f, 500.f);
					const float Y = -3500.f * FMath::Sin(X/7000.f) - 1500.f * FMath::Sin(X/2300.f + 1.3f);
					P = FVector(X, Y + (g%2 ? -1.f : 1.f) * FMath::FRandRange(620.f, 950.f), 0);
				}
				const bool bFarEnough = bTest || (FVector::Dist2D(P, TownCenter) > G.MinDist && FVector::Dist2D(P, CarStart) > G.MinDist
					&& (!Cabin || FVector::Dist2D(P, Cabin->GetActorLocation()) > 2500.f));
				float Z = 0.f;
				bool bRoad = false;
				if (bFarEnough && GroundAt(FVector2D(P), Z, &bRoad) && !bRoad)
				{
					GroupCenter = FVector(P.X, P.Y, Z);
					bFound = true;
				}
			}
			if (!bFound)
			{
				continue;
			}
			for (int32 m = 0; m < G.PerGroup; ++m)
			{
				const float Half = HorrorArt::AnimalCapsuleHalfHeight(G.Kind);
				FVector Spot = FVector::ZeroVector;
				bool bFree = false;
				for (int32 Attempt = 0; Attempt < 36 && !bFree; ++Attempt)
				{
					const float Angle = m * 137.5f + Attempt * 53.f;
					const float Radius = m == 0 && Attempt == 0 ? 0.f : FMath::FRandRange(270.f, Attempt < 12 ? 680.f : 1300.f);
					const FVector Candidate = GroupCenter + FRotator(0, Angle, 0).Vector() * Radius;
					bFree = FindGround(Candidate, Spot) && FMath::Abs(Spot.Z - 140.f - GroupCenter.Z) < 250.f;
				}
				if (!bFree && G.Kind == EAnimalKind::Deer)
				{
					for (int32 Retry = 0; Retry < 24 && !bFree; ++Retry)
					{
						const FVector Candidate(FMath::FRandRange(-PlayArea, PlayArea), FMath::FRandRange(-PlayArea, PlayArea), 0);
						bFree = FVector::Dist2D(Candidate, TownCenter) > G.MinDist &&
							FVector::Dist2D(Candidate, CarStart) > G.MinDist &&
							(!Cabin || FVector::Dist2D(Candidate, Cabin->GetActorLocation()) > 2500.f) &&
							FindGround(Candidate, Spot);
					}
				}
				if (!bFree) continue;
				Spot.Z += Half - 110.f;
				const FTransform T(FRotator(0.f, FMath::FRandRange(0.f, 360.f), 0.f), Spot);
				AWildAnimal* Animal = GetWorld()->SpawnActorDeferred<AWildAnimal>(AWildAnimal::StaticClass(), T, nullptr, nullptr,
					ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn);
				if (Animal)
				{
					Animal->InitKind(G.Kind, G.Kind == EAnimalKind::Deer ? (m == 5 ? 2 : (m % 2)) : 0);
					Animal->FinishSpawning(T);
					++Spawned;
					if (G.Kind == EAnimalKind::Deer) ++DeerCount;
				}
			}
		}
	}
	UE_LOG(LogHorrorGame, Display, TEXT("Story: %d animals in the forest, %d deer"), Spawned, DeerCount);
}

void AHorrorGameMode::SpawnMonsterPlayer(APlayerController* PC)
{
	if (!PC)
	{
		return;
	}
	// Уже бродит скинволкер под управлением ИИ — игрок вселяется в него
	ASkinwalker* Monster = nullptr;
	for (TActorIterator<ASkinwalker> It(GetWorld()); It; ++It)
	{
		if (!It->IsPlayerControlled() && It->GetState() != ESkinwalkerState::Dying)
		{
			Monster = *It;
			break;
		}
	}
	if (!Monster)
	{
		// Иначе — в лесу, подальше от машины и посёлка
		FVector Spot = CarStart + FVector(0.f, 9000.f, 0.f);
		Spot.Z += 500.f;
		const FVector Center = CarStart.IsZero() ? FVector::ZeroVector : CarStart;
		for (int32 Try = 0; Try < 40; ++Try)
		{
			const FVector Dir = FRotator(0.f, FMath::FRandRange(0.f, 360.f), 0.f).Vector();
			FVector Candidate = Center + Dir * FMath::FRandRange(8000.f, 12000.f);
			if (FMath::Abs(Candidate.X) < PlayArea && FMath::Abs(Candidate.Y) < PlayArea && IsFarFromHouses(Candidate, 4000.f)
				&& FindGround(Candidate, Spot))
			{
				break;
			}
		}
		const FTransform T((Center - Spot).GetSafeNormal2D().Rotation(), Spot + FVector(0.f, 0.f, 60.f));
		Monster = GetWorld()->SpawnActorDeferred<ASkinwalker>(ASkinwalker::StaticClass(), T, nullptr, nullptr,
			ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn);
		if (!Monster)
		{
			return;
		}
		Monster->AutoPossessAI = EAutoPossessAI::Disabled;
		Monster->FinishSpawning(T);
	}
	if (AController* OldAI = Monster->GetController())
	{
		OldAI->UnPossess();
		OldAI->Destroy();
	}
	PC->Possess(Monster);
	PC->ClientSetRotation(Monster->GetActorRotation());
	bMonsterSpawned = true;
	UE_LOG(LogHorrorGame, Display, TEXT("A player is the skinwalker at %s"), *Monster->GetActorLocation().ToCompactString());
}

void AHorrorGameMode::PlaceAmmo()
{
	int32 Placed = 0;
	auto Drop = [this, &Placed](const FVector& Near, float Spread)
	{
		for (int32 Try = 0; Try < 10; ++Try)
		{
			FVector Spot;
			const FVector P = Near + FRotator(0.f, FMath::FRandRange(0.f, 360.f), 0.f).Vector() * FMath::FRandRange(0.f, Spread);
			if (FindGround(P, Spot))
			{
				SpawnInteractable((int32)EInteractKind::Ammo, Placed++, Spot - FVector(0.f, 0.f, 140.f), FRotator(0.f, FMath::FRandRange(0.f, 360.f), 0.f));
				return;
			}
		}
	};
	// У машины — запас из багажника
	if (!CarStart.IsZero())
	{
		Drop(CarStart + FVector(-500.f, 250.f, 0.f), 150.f);
	}
	// В посёлке — у трёх домов
	for (int32 i = 0; i < Houses.Num() && i < 9; i += 3)
	{
		Drop(Houses[i]->GetActorLocation(), 900.f);
	}
	// В хижине деда — на столе рядом с дневником
	if (Cabin)
	{
		const FVector OnTable = Cabin->GetActorTransform().TransformPosition(ACabin::JournalSpot() + FVector(0.f, 45.f, 0.f));
		SpawnInteractable((int32)EInteractKind::Ammo, Placed++, OnTable, Cabin->GetActorRotation());
	}
	// Тайники охотников по всему лесу — ради них стоит уходить далеко
	for (int32 k = 0; k < 14; ++k)
	{
		const FVector P(FMath::FRandRange(-PlayArea, PlayArea) * 0.92f, FMath::FRandRange(-PlayArea, PlayArea) * 0.92f, 0.f);
		if (IsFarFromHouses(P, 5000.f))
		{
			Drop(P, 300.f);
		}
	}
	UE_LOG(LogHorrorGame, Display, TEXT("Story: %d ammo boxes"), Placed);
}

AStoryInteractable* AHorrorGameMode::SpawnInteractable(int32 Kind, int32 Index, const FVector& Location, const FRotator& Rotation)
{
	const FTransform T(Rotation, Location);
	AStoryInteractable* Item = GetWorld()->SpawnActorDeferred<AStoryInteractable>(AStoryInteractable::StaticClass(), T, nullptr, nullptr,
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (Item)
	{
		Item->Init((EInteractKind)Kind, Index);
		Item->FinishSpawning(T);
	}
	return Item;
}

AStoryProp* AHorrorGameMode::SpawnProp(int32 Kind, const FVector& Location, const FRotator& Rotation)
{
	const FTransform T(Rotation, Location);
	AStoryProp* Prop = GetWorld()->SpawnActorDeferred<AStoryProp>(AStoryProp::StaticClass(), T, nullptr, nullptr,
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (Prop)
	{
		Prop->Init((EPropKind)Kind);
		Prop->FinishSpawning(T);
	}
	return Prop;
}

// ================================================================ тест: начать с главы

void AHorrorGameMode::ApplyTestStage()
{
	FString Name;
	FParse::Value(FCommandLine::Get(), TEXT("StoryStage="), Name);
	const UEnum* Enum = StaticEnum<EStoryStage>();
	const int64 Value = Enum ? Enum->GetValueByNameString(Name) : INDEX_NONE;
	if (Value == INDEX_NONE)
	{
		UE_LOG(LogHorrorGame, Warning, TEXT("Unknown -StoryStage=%s"), *Name);
		return;
	}
	AHorrorGameState* Story = GetStory();
	const EStoryStage Target = (EStoryStage)Value;
	if (Target >= EStoryStage::Town)
	{
		for (TActorIterator<AHorrorCar> It(GetWorld()); It; ++It)
		{
			It->KillEngine();
		}
	}
	if (Target >= EStoryStage::FindCabin)
	{
		Story->NotesFound = Story->NotesTotal;
		for (TActorIterator<AStoryInteractable> It(GetWorld()); It; ++It)
		{
			if (It->GetKind() == EInteractKind::Note)
			{
				It->SetUsed();
				Story->NotesMask |= 1 << It->GetIndex();
			}
		}
		PlaceLanterns();
	}
	if (Target >= EStoryStage::Night)
	{
		Story->bStoveLit = true;
		Story->bJournalRead = true;
		Story->FireFuel = AHorrorGameState::MaxFireFuel;
	}
	GoToStage(Target);

	// Переносим игроков к месту главы
	FVector Spot = CarStart + FVector(0.f, 400.f, 0.f);
	FVector LookAt = TownCenter;
	if (Target == EStoryStage::Town)
	{
		// Рядом с ближайшей запиской, лицом к ней
		Spot = TownCenter;
		for (TActorIterator<AStoryInteractable> It(GetWorld()); It; ++It)
		{
			if (It->GetKind() == EInteractKind::Note)
			{
				LookAt = It->GetActorLocation() + FVector(0.f, 0.f, 90.f);
				Spot = It->GetActorLocation() - It->GetActorForwardVector() * 450.f;
				break;
			}
		}
	}
	if (Target == EStoryStage::FindCabin)
	{
		Spot = TownCenter + (Cabin->GetActorLocation() - TownCenter).GetSafeNormal2D() * 2500.f;
		LookAt = Cabin->GetActorLocation();
	}
	const bool bOutside = FParse::Param(FCommandLine::Get(), TEXT("StoryOutside"));
	if (Target >= EStoryStage::Cabin && Cabin)
	{
		Spot = Cabin->GetActorTransform().TransformPosition(bOutside ? FVector(1300.f, 500.f, 160.f) : FVector(80.f, -60.f, 100.f));
		LookAt = bOutside ? Cabin->GetActorLocation() + FVector(0.f, 0.f, 150.f) : (Stove ? Stove->GetActorLocation() + FVector(0.f, 0.f, 60.f) : Spot);
	}
	const bool bAtLair = Target == EStoryStage::Lair && FParse::Param(FCommandLine::Get(), TEXT("StoryAtLair"));
	if (bAtLair)
	{
		Spot = LairLocation + (Cabin->GetActorLocation() - LairLocation).GetSafeNormal2D() * 420.f + FVector(0.f, 0.f, 120.f);
		LookAt = LairLocation + FVector(0.f, 0.f, 120.f);
	}
	int32 k = 0;
	for (AHorrorCharacter* P : GetLivingPlayers())
	{
		if (P->IsInCar())
		{
			P->GetCar()->Exit(P);
		}
		FVector Loc = Spot + FVector(0.f, k * 120.f, 0.f);
		if (Target < EStoryStage::Cabin || bOutside || bAtLair)
		{
			FVector Ground;
			if (FindGround(Loc, Ground))
			{
				Loc = Ground;
			}
		}
		P->TeleportTo(Loc, P->GetActorRotation(), false, true);
		if (APlayerController* PC = Cast<APlayerController>(P->GetController()))
		{
			PC->ClientSetRotation((LookAt - (Loc + FVector(0.f, 0.f, 64.f))).GetSafeNormal().Rotation());
		}
		if (bAtLair && k == 0)
		{
			P->SetTorch(true);
			Story->TorchHolder = P->GetPlayerState();
			if (FParse::Param(FCommandLine::Get(), TEXT("StoryAutoBurn")) && Hide)
			{
				TWeakObjectPtr<AHorrorCharacter> WeakP = P;
				FTimerHandle BurnHandle;
				GetWorldTimerManager().SetTimer(BurnHandle, [this, WeakP]()
				{
					if (WeakP.IsValid() && Hide)
					{
						WeakP->TeleportTo(Hide->GetActorLocation() + (Cabin->GetActorLocation() - Hide->GetActorLocation()).GetSafeNormal2D() * 250.f
							+ FVector(0.f, 0.f, 110.f), WeakP->GetActorRotation(), false, true);
						HandleInteract(WeakP.Get(), Hide);
					}
				}, 1.f, false);
			}
		}
		++k;
	}
	UE_LOG(LogHorrorGame, Display, TEXT("Story test: jumped to %s"), *Name);
}

// ================================================================ сюжет

void AHorrorGameMode::Say(TArrayView<const FStoryLine> Lines)
{
	for (const FStoryLine& Line : Lines)
	{
		SayLine(Line.Speaker, Line.Text, Line.Duration);
	}
}

void AHorrorGameMode::SayLine(const FString& Speaker, const FString& Text, float Duration)
{
	if (AHorrorGameState* Story = GetStory())
	{
		Story->MulticastSubtitle(Speaker, Text, Duration, StoryText::SpeakerColor(Speaker));
	}
}

void AHorrorGameMode::ShowReadable(AHorrorCharacter* Who, const FString& Title, const FString& Body)
{
	if (AHorrorPlayerController* PC = Who ? Cast<AHorrorPlayerController>(Who->GetController()) : nullptr)
	{
		PC->ClientShowReadable(Title, Body);
	}
}

void AHorrorGameMode::GoToStage(EStoryStage NewStage)
{
	AHorrorGameState* Story = GetStory();
	if (!Story || Story->Stage == NewStage || Story->IsEnding())
	{
		return;
	}
	UE_LOG(LogHorrorGame, Display, TEXT("Story: %s -> %s"), *UEnum::GetValueAsString(Story->Stage), *UEnum::GetValueAsString(NewStage));
	Story->SetStage(NewStage);
	const float Now = GetWorld()->GetTimeSeconds();
	switch (NewStage)
	{
	case EStoryStage::Town:
		for (TActorIterator<AHorrorCar> It(GetWorld()); It; ++It)
		{
			It->KillEngine();
		}
		if (ASkinwalker* S = GetSkinwalker())
		{
			S->AllowHuntAfter(100.f);
		}
		break;
	case EStoryStage::FindCabin:
		PlaceLanterns();
		break;
	case EStoryStage::Night:
		Story->NightEndTime = Story->GetServerWorldTimeSeconds() + Story->NightDuration;
		FakeGrandpaLine = 0;
		NextFakeGrandpa = Now + 40.f;
		break;
	case EStoryStage::Lair:
		PlaceLair();
		if (ASkinwalker* S = GetSkinwalker())
		{
			S->SetRage(false);
		}
		break;
	default:
		break;
	}
	TuneSkinwalker();
}

void AHorrorGameMode::TuneSkinwalker()
{
	ASkinwalker* S = GetSkinwalker();
	const AHorrorGameState* Story = GetStory();
	if (!S || !Story)
	{
		return;
	}
	switch (Story->Stage)
	{
	case EStoryStage::Drive:
	case EStoryStage::Town:
		S->IsolationDistance = 2200.f;
		S->HuntCooldown = 50.f;
		break;
	case EStoryStage::FindCabin:
	case EStoryStage::Cabin:
		S->IsolationDistance = 1900.f;
		S->HuntCooldown = 45.f;
		break;
	case EStoryStage::Night:
		S->IsolationDistance = 1500.f;
		S->HuntCooldown = 30.f;
		break;
	case EStoryStage::Lair:
		S->IsolationDistance = 1300.f;
		S->HuntCooldown = 25.f;
		break;
	default:
		break;
	}
}

void AHorrorGameMode::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (bStoryReady)
	{
		UpdateStory(DeltaSeconds);
	}
}

void AHorrorGameMode::UpdateStory(float DeltaSeconds)
{
	AHorrorGameState* Story = GetStory();
	if (!Story || Story->IsEnding())
	{
		return;
	}
	const TArray<AHorrorCharacter*> Players = GetLivingPlayers();
	const float Now = GetWorld()->GetTimeSeconds();

	// Факел у того, кого уже нет в игре, — снова в печи
	if (Story->TorchHolder && !Story->TorchHolder->GetPawn())
	{
		Story->TorchHolder = nullptr;
	}

	switch (Story->Stage)
	{
	case EStoryStage::Drive:
		for (const AHorrorCharacter* P : Players)
		{
			if (FVector::Dist2D(P->GetActorLocation(), TownCenter) < TownRadius)
			{
				GoToStage(EStoryStage::Town);
				Say(StoryText::TownArrival());
				break;
			}
		}
		break;

	case EStoryStage::FindCabin:
		for (const AHorrorCharacter* P : Players)
		{
			if (Cabin && (Cabin->IsInside(P->GetActorLocation())
				|| FVector::Dist2D(P->GetActorLocation(), Cabin->GetActorLocation()) < 750.f))
			{
				GoToStage(EStoryStage::Cabin);
				Say(StoryText::CabinFound());
				break;
			}
		}
		break;

	case EStoryStage::Night:
		if (Story->GetNightTimeLeft() <= 0.f)
		{
			GoToStage(EStoryStage::Lair);
			Say(StoryText::LairStart());
			break;
		}
		// «Дед» по рации зовёт выйти
		if (Now >= NextFakeGrandpa && FakeGrandpaLine < StoryText::FakeGrandpa().Num())
		{
			const FStoryLine& Line = StoryText::FakeGrandpa()[FakeGrandpaLine++];
			SayLine(Line.Speaker, Line.Text, Line.Duration);
			NextFakeGrandpa = Now + 55.f;
		}
		break;

	default:
		break;
	}
	UpdateFire(DeltaSeconds);
	UpdateBurn(DeltaSeconds);
}

void AHorrorGameMode::UpdateFire(float DeltaSeconds)
{
	AHorrorGameState* Story = GetStory();
	if (!Story->bStoveLit)
	{
		return;
	}
	const bool bWasBurning = Story->FireFuel > 0.f;
	// Ночью дрова прогорают быстрее: в хижине надо постоянно подкидывать
	const float Rate = Story->Stage == EStoryStage::Night ? 1.f : 0.4f;
	Story->FireFuel = FMath::Max(0.f, Story->FireFuel - Rate * DeltaSeconds);

	if (Story->FireFuel < 20.f && Story->FireFuel > 0.f && !bFireWarned && Story->Stage == EStoryStage::Night)
	{
		bFireWarned = true;
		SayLine(TEXT(""), StoryText::FireLow, 4.f);
	}
	if (Story->FireFuel > 30.f)
	{
		bFireWarned = false;
	}
	if (bWasBurning && Story->FireFuel <= 0.f)
	{
		bFireOut = true;
		if (Story->Stage == EStoryStage::Night)
		{
			SayLine(TEXT(""), StoryText::FireOut, 4.f);
			if (ASkinwalker* S = GetSkinwalker())
			{
				S->SetRage(true); // огонь погас — оно больше не ждёт
			}
		}
	}
}

void AHorrorGameMode::UpdateBurn(float DeltaSeconds)
{
	AHorrorGameState* Story = GetStory();
	if (!Story->bBurning)
	{
		return;
	}
	AHorrorCharacter* B = Burner.Get();
	static const bool bAutoBurn = FParse::Param(FCommandLine::Get(), TEXT("StoryAutoBurn")); // тест: «держит E» сам
	const bool bKeep = B && B->IsAlive() && B->HasTorch() && (B->IsHoldingInteract() || bAutoBurn) && Hide
		&& FVector::Dist2D(B->GetActorLocation(), Hide->GetActorLocation()) < Hide->GetUseRadius() + 80.f;
	if (!bKeep)
	{
		StopInteract(B);
		return;
	}
	Story->BurnProgress = FMath::Min(1.f, Story->BurnProgress + DeltaSeconds / BurnTime);
	const float Now = GetWorld()->GetTimeSeconds();
	if (Now >= NextBurnCrack)
	{
		NextBurnCrack = Now + 0.8f;
		Story->MulticastSfx(ESfx::Crack, Hide->GetActorLocation(), false, 0.8f, 3000.f);
	}
	if (Story->BurnProgress >= 1.f)
	{
		Win();
	}
}

bool AHorrorGameMode::HandleInteract(AHorrorCharacter* Who, AStoryInteractable* Item)
{
	AHorrorGameState* Story = GetStory();
	if (!Who || !Item || !Story || Story->IsEnding())
	{
		return false;
	}
	const FString Name = NameOf(Who);
	switch (Item->GetKind())
	{
	case EInteractKind::Note:
	{
		const int32 Index = Item->GetIndex();
		Item->SetUsed();
		Story->NotesMask |= 1 << Index;
		Story->NotesFound = FMath::Min(Story->NotesFound + 1, Story->NotesTotal);
		Story->MulticastSfx(ESfx::Paper, Item->GetActorLocation(), false, 1.f, 1500.f);
		ShowReadable(Who, StoryText::NoteTitle(Index), StoryText::NoteBody(Index));
		SayLine(TEXT(""), FString::Printf(TEXT("%s нашёл записку (%d/%d): %s"), *Name, Story->NotesFound, Story->NotesTotal,
			*StoryText::NoteSummary(Index)), 6.f);
		if (Story->Stage == EStoryStage::Drive)
		{
			GoToStage(EStoryStage::Town);
		}
		if (Story->NotesFound >= Story->NotesTotal && Story->Stage <= EStoryStage::Town)
		{
			GoToStage(EStoryStage::FindCabin);
			Say(StoryText::NotesDone());
		}
		return true;
	}

	case EInteractKind::Ammo:
		Who->GiveAmmo(5);
		Story->MulticastSfx(ESfx::Bolt, Item->GetActorLocation(), false, 0.6f, 1200.f);
		SayLine(TEXT(""), FString::Printf(TEXT("%s нашёл патроны."), *Name), 3.f);
		Item->Destroy();
		return true;

	case EInteractKind::Journal:
		ShowReadable(Who, StoryText::JournalTitle(), StoryText::JournalBody());
		Story->MulticastSfx(ESfx::Paper, Item->GetActorLocation(), false, 1.f, 1200.f);
		if (!Story->bJournalRead)
		{
			Story->bJournalRead = true;
			SayLine(TEXT(""), FString::Printf(TEXT("%s читает дневник деда. Огонь отпугивает его. Его сила — в первой шкуре."), *Name), 6.f);
		}
		break;

	case EInteractKind::Woodpile:
		Who->SetCarryingLog(true);
		Story->MulticastSfx(ESfx::Crack, Item->GetActorLocation(), false, 0.6f, 1500.f);
		return true;

	case EInteractKind::Stove:
		if (!Story->bStoveLit)
		{
			Story->bStoveLit = true;
			Story->FireFuel = KindlingFuel;
			bFireOut = false;
			Story->MulticastSfx(ESfx::Ignite, Item->GetActorLocation(), false, 1.f, 2500.f);
			SayLine(TEXT(""), FString::Printf(TEXT("%s растопил печь. В хижине теплеет."), *Name), 4.f);
			if (Who->IsCarryingLog())
			{
				Who->SetCarryingLog(false);
				Story->FireFuel += LogFuel;
			}
			break;
		}
		if (Who->IsCarryingLog())
		{
			const bool bWasOut = Story->FireFuel <= 0.f;
			Story->FireFuel = FMath::Min(AHorrorGameState::MaxFireFuel, Story->FireFuel + LogFuel);
			Who->SetCarryingLog(false);
			Story->MulticastSfx(ESfx::Ignite, Item->GetActorLocation(), false, 0.7f, 2000.f);
			if (bWasOut)
			{
				bFireOut = false;
				SayLine(TEXT(""), StoryText::FireBack, 3.f);
				if (ASkinwalker* S = GetSkinwalker())
				{
					S->SetRage(false);
				}
			}
			return true;
		}
		if (Story->Stage == EStoryStage::Lair && !Story->TorchHolder && Story->IsFireBurning())
		{
			Who->SetTorch(true);
			Story->TorchHolder = Who->GetPlayerState();
			Story->MulticastSfx(ESfx::Ignite, Item->GetActorLocation(), false, 1.f, 2000.f);
			SayLine(TEXT(""), FString::Printf(TEXT("%s %s"), *Name, StoryText::TorchTaken), 5.f);
			return true;
		}
		return false;

	case EInteractKind::Hide:
		if (Story->Stage == EStoryStage::Lair && Who->HasTorch() && !Story->bBurning)
		{
			Burner = Who;
			Story->bBurning = true;
			NextBurnCrack = 0.f;
			Story->MulticastSfx(ESfx::Ignite, Item->GetActorLocation(), false, 1.2f, 4000.f);
			if (Story->BurnProgress <= 0.f)
			{
				SayLine(TEXT(""), StoryText::BurnStart, 4.f);
			}
			if (ASkinwalker* S = GetSkinwalker())
			{
				S->SetRage(true); // чувствует, что горит его шкура
			}
			return true;
		}
		return false;
	}

	// Хижина: печь растоплена и дневник прочитан — начинается ночь
	if (Story->Stage == EStoryStage::Cabin && Story->bStoveLit && Story->bJournalRead)
	{
		GoToStage(EStoryStage::Night);
		Say(StoryText::NightStart());
	}
	else if (Story->Stage < EStoryStage::Cabin && Item->GetKind() != EInteractKind::Note && Story->bStoveLit && Story->bJournalRead)
	{
		// Нашли хижину раньше записок — сюжет догоняет
		GoToStage(EStoryStage::Night);
		Say(StoryText::NightStart());
	}
	return true;
}

void AHorrorGameMode::StopInteract(AHorrorCharacter* Who)
{
	AHorrorGameState* Story = GetStory();
	if (!Story || !Story->bBurning || (Who && Burner.Get() != Who))
	{
		return;
	}
	Story->bBurning = false;
	Burner = nullptr;
	if (ASkinwalker* S = GetSkinwalker())
	{
		S->SetRage(false);
	}
}

void AHorrorGameMode::TorchLost(AHorrorCharacter* Who)
{
	AHorrorGameState* Story = GetStory();
	if (!Who || !Story)
	{
		return;
	}
	Who->SetTorch(false);
	if (Story->TorchHolder == Who->GetPlayerState())
	{
		Story->TorchHolder = nullptr;
		SayLine(TEXT(""), StoryText::TorchDropped, 4.f);
	}
	StopInteract(Who);
}

void AHorrorGameMode::Win()
{
	AHorrorGameState* Story = GetStory();
	Story->bBurning = false;
	Story->BurnProgress = 1.f;
	if (Hide)
	{
		Hide->SetUsed();
	}
	if (ASkinwalker* S = GetSkinwalker())
	{
		S->Die();
	}
	Story->RestartDelay = 40.f;
	Story->SetStage(EStoryStage::Victory);
	Say(StoryText::Victory());
	UE_LOG(LogHorrorGame, Display, TEXT("Story: VICTORY"));
	GetWorldTimerManager().SetTimer(RestartTimer, [this]()
	{
		GetWorld()->ServerTravel(TEXT("?Restart"), false);
	}, Story->RestartDelay, false);
}

void AHorrorGameMode::Lose()
{
	AHorrorGameState* Story = GetStory();
	if (Story)
	{
		Story->RestartDelay = 20.f;
		Story->SetStage(EStoryStage::Lost);
		Say(StoryText::Lost());
	}
	const float Delay = Story ? Story->RestartDelay : 20.f;
	UE_LOG(LogHorrorGame, Display, TEXT("Everyone is taken, restarting in %.0fs"), Delay);
	GetWorldTimerManager().SetTimer(RestartTimer, [this]()
	{
		GetWorld()->ServerTravel(TEXT("?Restart"), false);
	}, Delay, false);
}

// ================================================================ скинволкер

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
	const bool bTestAnimal = TestMode.Equals(TEXT("animal"), ESearchCase::IgnoreCase);

	FVector Location = FVector::ZeroVector;
	bool bFound = false;
	if (bTest)
	{
		// Прямо перед игроком
		const FVector Forward = Anchor->GetActorForwardVector().GetSafeNormal2D();
		for (int32 Try = 0; Try < 12 && !bFound; ++Try)
		{
			const FVector Dir = Forward.RotateAngleAxis((Try % 2 ? 1.f : -1.f) * Try * 12.f, FVector::UpVector);
			bFound = FindGround(Anchor->GetActorLocation() + Dir * (bTestDisguise || bTestAnimal ? 900.f : 1500.f), Location);
		}
	}
	for (int32 Try = 0; Try < 40 && !bFound; ++Try)
	{
		// Где-то в лесу, в 60–100 м от игроков
		const FVector Dir = FRotator(0.f, FMath::FRandRange(0.f, 360.f), 0.f).Vector();
		FVector Candidate = Anchor->GetActorLocation() + Dir * FMath::FRandRange(6000.f, 10000.f);
		if (FMath::Abs(Candidate.X) < PlayArea && FMath::Abs(Candidate.Y) < PlayArea)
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
		else if (bTestAnimal)
		{
			Skinwalker->StartAnimalForm(EAnimalKind::Deer);
			Skinwalker->AllowHuntAfter(1000.f);
		}
		else
		{
			Skinwalker->AllowHuntAfter(1.f);
		}
	}
	TuneSkinwalker();
	UE_LOG(LogHorrorGame, Display, TEXT("Skinwalker spawn %s (test=%d)"), *Location.ToCompactString(), bTest ? 1 : 0);
}

void AHorrorGameMode::PlayerTaken(AHorrorCharacter* Victim)
{
	if (!Victim)
	{
		return;
	}
	if (Victim->HasTorch())
	{
		TorchLost(Victim);
	}
	if (AHorrorPlayerState* PS = Victim->GetPlayerState<AHorrorPlayerState>())
	{
		PS->SetTaken();
	}
	SayLine(TEXT(""), FString::Printf(TEXT("%s пропал в темноте."), *NameOf(Victim)), 4.f);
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
		if (HPS && !HPS->IsTaken() && !HPS->IsMonster())
		{
			return;
		}
	}
	Lose();
}
