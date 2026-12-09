#include "Skinwalker.h"

#include "HorrorCharacter.h"
#include "HorrorGameMode.h"
#include "HorrorPlayerState.h"
#include "SurvivalComponent.h"
#include "AIController.h"
#include "Components/CapsuleComponent.h"
#include "Components/SpotLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/GameStateBase.h"
#include "Kismet/GameplayStatics.h"
#include "Components/AudioComponent.h"
#include "Misc/CommandLine.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundWave.h"
#include "TimerManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Navigation/PathFollowingComponent.h"
#include "NavigationSystem.h"
#include "Net/UnrealNetwork.h"
#include "UObject/ConstructorHelpers.h"

DEFINE_LOG_CATEGORY_STATIC(LogSkinwalker, Log, All);

namespace
{
	constexpr float CapsuleHalfHeight = 120.f;
	constexpr float MapHalfSize = 16000.f; // дальше — горы по краю карты
}

ASkinwalker::ASkinwalker()
{
	PrimaryActorTick.bCanEverTick = true;
	bReplicates = true;
	SetReplicatingMovement(true);

	GetCapsuleComponent()->InitCapsuleSize(40.f, CapsuleHalfHeight);

	AIControllerClass = AAIController::StaticClass();
	AutoPossessAI = EAutoPossessAI::PlacedInWorldOrSpawned;
	bUseControllerRotationYaw = false;
	GetCharacterMovement()->bOrientRotationToMovement = true;
	GetCharacterMovement()->RotationRate = FRotator(0.f, 540.f, 0.f);
	GetCharacterMovement()->MaxWalkSpeed = StalkSpeed;

	auto MakeBody = [this](const TCHAR* Name)
	{
		UStaticMeshComponent* Comp = CreateDefaultSubobject<UStaticMeshComponent>(Name);
		Comp->SetupAttachment(GetCapsuleComponent());
		Comp->SetRelativeLocation(FVector(0.f, 0.f, -CapsuleHalfHeight));
		Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Comp->SetCanEverAffectNavigation(false);
		return Comp;
	};
	MonsterBody = MakeBody(TEXT("MonsterBody"));
	DisguiseBody = MakeBody(TEXT("DisguiseBody"));
	DisguiseBody->SetVisibility(false);
	// Модели грузятся в BeginPlay (см. HorrorCharacter)
	MonsterMesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(TEXT("/Game/Environment/Meshes/SM_Skinwalker.SM_Skinwalker")));
	DisguiseMesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(TEXT("/Game/Environment/Meshes/SM_Player.SM_Player")));

	// В облике игрока у него тоже фонарик — только иногда мигает
	Flashlight = CreateDefaultSubobject<USpotLightComponent>(TEXT("Flashlight"));
	Flashlight->SetupAttachment(GetCapsuleComponent());
	Flashlight->SetRelativeLocation(FVector(25.f, 18.f, -20.f));
	Flashlight->IntensityUnits = ELightUnits::Candelas;
	Flashlight->Intensity = 110.f;
	Flashlight->AttenuationRadius = 2600.f;
	Flashlight->InnerConeAngle = 9.f;
	Flashlight->OuterConeAngle = 24.f;
	Flashlight->LightColor = FColor(255, 238, 205);
	Flashlight->SetVisibility(false);
}

void ASkinwalker::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ASkinwalker, State);
	DOREPLIFETIME(ASkinwalker, DisguiseColor);
	DOREPLIFETIME(ASkinwalker, Victim);
}

void ASkinwalker::BeginPlay()
{
	Super::BeginPlay();
	MonsterBody->SetStaticMesh(MonsterMesh.LoadSynchronous());
	DisguiseBody->SetStaticMesh(DisguiseMesh.LoadSynchronous());
	TwitchTimer = FMath::FRandRange(4.f, 9.f);
	if (HasAuthority())
	{
		NextHuntTime = GetWorld()->GetTimeSeconds() + HuntStartDelay;
		const bool bTest = FString(FCommandLine::Get()).Contains(TEXT("-SkinwalkerTest"));
		NextMimicTime = GetWorld()->GetTimeSeconds() + (bTest ? 6.f : 30.f);
		UE_LOG(LogSkinwalker, Display, TEXT("Skinwalker spawned at %s, hunt in %.0fs"),
			*GetActorLocation().ToCompactString(), HuntStartDelay);
	}
	ApplyAppearance();
}

void ASkinwalker::AllowHuntAfter(float Seconds)
{
	NextHuntTime = GetWorld()->GetTimeSeconds() + Seconds;
}

void ASkinwalker::StartDisguisedAs(int32 ColorIndex)
{
	DisguiseColor = ColorIndex;
	NextHuntTime = GetWorld()->GetTimeSeconds() + DisguiseHuntDelay;
	SetState(ESkinwalkerState::Disguised);
}

// ---------------------------------------------------------------- внешний вид

void ASkinwalker::OnRep_Appearance()
{
	ApplyAppearance();
}

void ASkinwalker::ApplyAppearance()
{
	const bool bDisguised = State == ESkinwalkerState::Disguised && DisguiseColor != INDEX_NONE;
	MonsterBody->SetVisibility(!bDisguised);
	DisguiseBody->SetVisibility(bDisguised);
	Flashlight->SetVisibility(bDisguised);
	if (bDisguised)
	{
		if (!DisguiseMaterial)
		{
			const int32 Slot = DisguiseBody->GetMaterialIndex(TEXT("MI_Parka"));
			DisguiseMaterial = DisguiseBody->CreateDynamicMaterialInstance(Slot == INDEX_NONE ? 0 : Slot);
		}
		if (DisguiseMaterial)
		{
			DisguiseMaterial->SetVectorParameterValue(TEXT("Tint"), AHorrorPlayerState::GetParkaColor(DisguiseColor));
		}
	}
}

void ASkinwalker::UpdateVisuals(float DeltaSeconds)
{
	const float Time = GetWorld()->GetTimeSeconds();
	const float Speed = GetVelocity().Size2D();

	if (MonsterBody->IsVisible())
	{
		// На бегу наклоняется вперёд и дёргается из стороны в сторону
		const float Lean = FMath::GetMappedRangeValueClamped(FVector2D(0.f, HuntSpeed), FVector2D(0.f, 22.f), Speed);
		const float Bob = FMath::Abs(FMath::Sin(Time * 8.f)) * FMath::Min(Speed, HuntSpeed) * 0.015f;
		MonsterBody->SetRelativeLocationAndRotation(
			FVector(0.f, 0.f, -CapsuleHalfHeight + Bob),
			FRotator(-Lean, 0.f, FMath::Sin(Time * 8.f) * Speed * 0.006f));
	}

	if (DisguiseBody->IsVisible())
	{
		// Почти как человек: но иногда голова-тело резко заваливается набок
		TwitchTimer -= DeltaSeconds;
		const float Roll = TwitchTimer < 0.3f ? 22.f : 0.f;
		if (TwitchTimer <= 0.f)
		{
			TwitchTimer = FMath::FRandRange(5.f, 11.f);
		}
		DisguiseBody->SetRelativeRotation(FRotator(0.f, 0.f, Roll));

		FlickerTimer -= DeltaSeconds;
		Flashlight->SetVisibility(FlickerTimer > 0.15f);
		if (FlickerTimer <= 0.f)
		{
			FlickerTimer = FMath::FRandRange(3.f, 9.f);
		}
		Flashlight->SetWorldRotation(GetActorRotation() + FRotator(-10.f, 0.f, 0.f));
	}
}

// ---------------------------------------------------------------- Tick / мозг

void ASkinwalker::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	UpdateVisuals(DeltaSeconds);

	if (!HasAuthority())
	{
		return;
	}
	StateTime += DeltaSeconds;
	ThinkTimer -= DeltaSeconds;
	if (ThinkTimer <= 0.f)
	{
		ThinkTimer = 0.25f;
		Think();
	}

	// В облике, когда стоит, — поворачивается к ближайшему игроку и смотрит
	if (State == ESkinwalkerState::Disguised && GetVelocity().Size2D() < 20.f)
	{
		const AHorrorCharacter* Nearest = nullptr;
		float Best = 1200.f;
		for (AHorrorCharacter* P : GetPrey())
		{
			const float D = GetDistanceTo(P);
			if (D < Best)
			{
				Best = D;
				Nearest = P;
			}
		}
		if (Nearest)
		{
			const FRotator Want = (Nearest->GetActorLocation() - GetActorLocation()).GetSafeNormal2D().Rotation();
			SetActorRotation(FMath::RInterpTo(GetActorRotation(), Want, DeltaSeconds, 3.f));
		}
	}
}

void ASkinwalker::Think()
{
	const TArray<AHorrorCharacter*> Prey = GetPrey();
	const float Now = GetWorld()->GetTimeSeconds();
	UCharacterMovementComponent* Movement = GetCharacterMovement();

	// Застрял (дерево, машина, нет пути) — пару секунд идёт напрямик
	if (GetVelocity().Size2D() > 80.f)
	{
		LastProgressTime = Now;
	}
	else if (Now - LastProgressTime > 1.5f && Now > DirectMoveUntil + 2.f)
	{
		DirectMoveUntil = Now + 2.f;
	}

	if (Prey.Num() == 0 && State != ESkinwalkerState::Dragging)
	{
		if (AAIController* AI = Cast<AAIController>(GetController()))
		{
			AI->StopMovement();
		}
		return;
	}

	switch (State)
	{
	case ESkinwalkerState::Stalking:
	{
		AHorrorCharacter* T = PickTarget(Prey);
		Target = T;
		if (Now >= NextHuntTime && !T->IsInCar() && GetIsolation(T, Prey) > IsolationDistance)
		{
			SetState(ESkinwalkerState::Hunting);
			break;
		}
		if (AHorrorCharacter* Watcher = FindWatcher(Prey))
		{
			// Заметили — рывком уходит в темноту
			Movement->MaxWalkSpeed = HuntSpeed;
			MoveToPoint(AwayFrom({Watcher}, 2500.f), 200.f);
			break;
		}
		Movement->MaxWalkSpeed = StalkSpeed;
		const float Wave = FMath::Sin(Now * 0.15f + GetUniqueID() * 0.37f);
		const FVector Behind = T->GetActorLocation() - T->GetActorForwardVector() * StalkDistance
			+ T->GetActorRightVector() * Wave * 1500.f;
		MoveToPoint(ClampToMap(Behind), 400.f);
		break;
	}

	case ESkinwalkerState::Hunting:
	{
		AHorrorCharacter* T = Target.Get();
		if (!T || !Prey.Contains(T))
		{
			T = PickTarget(Prey);
			Target = T;
		}
		Movement->MaxWalkSpeed = HuntSpeed;
		if (T->IsInCar())
		{
			SetState(ESkinwalkerState::Stalking); // заперлись в машине — ждёт дальше
			break;
		}
		if ((StateTime > 2.f && GetIsolation(T, Prey) < RegroupDistance) || StateTime > 45.f)
		{
			Retreat(); // жертва вернулась к своим или убежала
			break;
		}
		const FVector Delta = T->GetActorLocation() - GetActorLocation();
		if (FMath::Fmod(StateTime, 2.f) < 0.25f)
		{
			const FFindFloorResult& Floor = Movement->CurrentFloor;
			UE_LOG(LogSkinwalker, Verbose, TEXT("Hunting: dist2d=%.0f dz=%.0f speed=%.0f mode=%d floor=%s/%s me=%s"),
				Delta.Size2D(), Delta.Z, GetVelocity().Size2D(), (int32)Movement->MovementMode,
				*GetNameSafe(Floor.HitResult.GetActor()), *GetNameSafe(Floor.HitResult.GetComponent()),
				*GetActorLocation().ToCompactString());
		}
		if (Delta.Size2D() < 210.f && FMath::Abs(Delta.Z) < 300.f)
		{
			Grab(T);
			break;
		}
		MoveToTarget(T, 30.f);
		break;
	}

	case ESkinwalkerState::Dragging:
		Movement->MaxWalkSpeed = DragSpeed;
		if (!Victim)
		{
			SetState(ESkinwalkerState::Stalking);
			break;
		}
		if (FVector::Dist2D(GetActorLocation(), DragGoal) < 400.f || StateTime > MaxDragTime)
		{
			FinishDrag();
			break;
		}
		MoveToPoint(DragGoal, 150.f);
		break;

	case ESkinwalkerState::Fleeing:
		Movement->MaxWalkSpeed = HuntSpeed;
		if (StateTime > 10.f)
		{
			SetState(ESkinwalkerState::Stalking);
			break;
		}
		MoveToPoint(AwayFrom(Prey, 3000.f), 300.f);
		break;

	case ESkinwalkerState::Disguised:
	{
		AHorrorCharacter* T = PickTarget(Prey);
		if (Now >= NextHuntTime && !T->IsInCar() && GetIsolation(T, Prey) > IsolationDistance)
		{
			// Кто-то остался один — подходит «как свой» и хватает вблизи
			Target = T;
			Movement->MaxWalkSpeed = DisguiseSpeed * 1.3f;
			if (GetDistanceTo(T) < 260.f)
			{
				Grab(T);
			}
			else
			{
				MoveToTarget(T, 100.f);
			}
			break;
		}
		// Иначе держится возле группы, как обычный игрок
		Movement->MaxWalkSpeed = DisguiseSpeed;
		FVector Center = FVector::ZeroVector;
		float Nearest = TNumericLimits<float>::Max();
		for (const AHorrorCharacter* P : Prey)
		{
			Center += P->GetActorLocation();
			Nearest = FMath::Min(Nearest, GetDistanceTo(P));
		}
		Center /= Prey.Num();
		if (Nearest < 450.f)
		{
			if (AAIController* AI = Cast<AAIController>(GetController()))
			{
				AI->StopMovement();
			}
		}
		else
		{
			const FVector Offset = FRotator(0.f, GetUniqueID() % 360, 0.f).Vector() * 600.f;
			MoveToPoint(Center + Offset, 250.f);
		}
		break;
	}
	}

	ScareWatchers(Prey, 0.25f);
	if (Now >= NextMimicTime)
	{
		TryMimic(Prey, Now);
	}
}

void ASkinwalker::SetState(ESkinwalkerState NewState)
{
	if (State != NewState)
	{
		UE_LOG(LogSkinwalker, Display, TEXT("Skinwalker: %s -> %s"),
			*UEnum::GetValueAsString(State), *UEnum::GetValueAsString(NewState));
	}
	State = NewState;
	StateTime = 0.f;
	ApplyAppearance();
}

void ASkinwalker::Retreat()
{
	DropVictim();
	DisguiseColor = INDEX_NONE; // раскрыт — облик потерян
	MimicSource = nullptr;
	Target = nullptr;
	NextHuntTime = GetWorld()->GetTimeSeconds() + HuntCooldown;
	SetState(ESkinwalkerState::Fleeing);
}

void ASkinwalker::Grab(AHorrorCharacter* Player)
{
	if (!Player || Player->GetSurvivorState() == ESurvivorState::Dragged || Player->IsInCar())
	{
		return;
	}
	Victim = Player;
	Target = Player;
	Player->SetDragged(this);

	TArray<AHorrorCharacter*> Others = GetPrey();
	Others.Remove(Player);
	if (Others.Num() > 0)
	{
		DragGoal = AwayFrom(Others, DragDistance);
	}
	else
	{
		DragGoal = FarPointToward(FRotator(0.f, FMath::FRandRange(0.f, 360.f), 0.f).Vector(), DragDistance);
	}
	UE_LOG(LogSkinwalker, Display, TEXT("Skinwalker grabbed %s, dragging %.0f m away"), *GetNameSafe(Player),
		FVector::Dist2D(DragGoal, GetActorLocation()) / 100.f);
	SetState(ESkinwalkerState::Dragging);
}

void ASkinwalker::DropVictim()
{
	if (Victim)
	{
		UE_LOG(LogSkinwalker, Display, TEXT("Skinwalker dropped %s"), *GetNameSafe(Victim));
		Victim->ReleaseFromDrag(4.f);
		Victim = nullptr;
	}
}

void ASkinwalker::FinishDrag()
{
	AHorrorCharacter* Taken = Victim;
	Victim = nullptr;
	if (!Taken)
	{
		SetState(ESkinwalkerState::Stalking);
		return;
	}
	const int32 Color = Taken->GetColorIndex();
	MimicSource = Taken->GetPlayerState<AHorrorPlayerState>();
	NextMimicTime = GetWorld()->GetTimeSeconds() + FMath::FRandRange(8.f, 14.f);
	UE_LOG(LogSkinwalker, Display, TEXT("Skinwalker took %s and wears colour %d"), *GetNameSafe(Taken), Color);
	if (AHorrorGameMode* GameMode = GetWorld()->GetAuthGameMode<AHorrorGameMode>())
	{
		GameMode->PlayerTaken(Taken);
	}
	DisguiseColor = Color;
	NextHuntTime = GetWorld()->GetTimeSeconds() + DisguiseHuntDelay;
	SetState(ESkinwalkerState::Disguised);
}

bool ASkinwalker::ReactToConfront(AHorrorCharacter* Who)
{
	if (!Who || !HasAuthority())
	{
		return false;
	}
	const float Dist = GetDistanceTo(Who);
	const TArray<AHorrorCharacter*> Prey = GetPrey();

	switch (State)
	{
	case ESkinwalkerState::Dragging:
		if (Dist < 450.f)
		{
			UE_LOG(LogSkinwalker, Display, TEXT("Skinwalker: victim rescued by %s"), *GetNameSafe(Who));
			Retreat();
			return true;
		}
		break;

	case ESkinwalkerState::Hunting:
		// Отбиться можно только вдвоём: товарищ рядом или напали не на тебя
		if (Dist < 350.f && (Target.Get() != Who || GetIsolation(Who, Prey) < 700.f))
		{
			Retreat();
			return true;
		}
		break;

	case ESkinwalkerState::Disguised:
		if (Dist < 350.f)
		{
			if (GetIsolation(Who, Prey) > RegroupDistance)
			{
				Grab(Who); // один на один проверять опасно
			}
			else
			{
				UE_LOG(LogSkinwalker, Display, TEXT("Skinwalker exposed by %s"), *GetNameSafe(Who));
				Retreat();
			}
			return true;
		}
		break;

	default:
		break;
	}
	return false;
}

// ---------------------------------------------------------------- движение

void ASkinwalker::MoveToPoint(const FVector& Goal, float AcceptRadius)
{
	AAIController* AI = Cast<AAIController>(GetController());
	if (!AI)
	{
		return;
	}
	FVector Dest = Goal;
	if (UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld()))
	{
		FNavLocation Projected;
		if (Nav->ProjectPointToNavigation(Goal, Projected, FVector(1500.f, 1500.f, 6000.f)))
		{
			Dest = Projected.Location;
		}
	}
	// Без навигации (ещё строится) или застрял — просто идёт напрямик
	const bool bDirect = GetWorld()->GetTimeSeconds() < DirectMoveUntil;
	if (bDirect || AI->MoveToLocation(Dest, AcceptRadius, false, true, false, true, nullptr, true) == EPathFollowingRequestResult::Failed
		|| AI->GetMoveStatus() == EPathFollowingStatus::Idle)
	{
		AI->MoveToLocation(Dest, AcceptRadius, false, false, false, true, nullptr, true);
	}
}

void ASkinwalker::MoveToTarget(AActor* Goal, float AcceptRadius)
{
	AAIController* AI = Cast<AAIController>(GetController());
	if (!AI || !Goal)
	{
		return;
	}
	const bool bDirect = GetWorld()->GetTimeSeconds() < DirectMoveUntil;
	if (bDirect || AI->MoveToActor(Goal, AcceptRadius, false, true, true, nullptr, true) == EPathFollowingRequestResult::Failed
		|| AI->GetMoveStatus() == EPathFollowingStatus::Idle)
	{
		AI->MoveToLocation(Goal->GetActorLocation(), AcceptRadius, false, false, false, true, nullptr, true);
	}
}

// ---------------------------------------------------------------- вспомогательное

TArray<AHorrorCharacter*> ASkinwalker::GetPrey() const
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

float ASkinwalker::GetIsolation(const AHorrorCharacter* Player, const TArray<AHorrorCharacter*>& Players) const
{
	float Nearest = 1.0e9f;
	if (!Player)
	{
		return 0.f;
	}
	for (const AHorrorCharacter* Other : Players)
	{
		if (Other != Player)
		{
			Nearest = FMath::Min(Nearest, Player->GetDistanceTo(Other));
		}
	}
	return Nearest;
}

AHorrorCharacter* ASkinwalker::PickTarget(const TArray<AHorrorCharacter*>& Players) const
{
	AHorrorCharacter* Best = nullptr;
	float BestScore = -TNumericLimits<float>::Max();
	for (AHorrorCharacter* P : Players)
	{
		// Самый одинокий, а из равных — ближайший
		float Score = FMath::Min(GetIsolation(P, Players), 100000.f) - GetDistanceTo(P) * 0.05f;
		if (P->IsInCar())
		{
			Score -= 1.0e6f; // в машине его не достать
		}
		if (Score > BestScore)
		{
			BestScore = Score;
			Best = P;
		}
	}
	return Best;
}

bool ASkinwalker::IsSeenBy(const AHorrorCharacter* Player, float MaxDistance, float MinDot) const
{
	if (!Player)
	{
		return false;
	}
	const FVector Eye = Player->GetPawnViewLocation();
	const FVector ToMe = GetActorLocation() + FVector(0.f, 0.f, 60.f) - Eye;
	const float Dist = ToMe.Size();
	if (Dist > MaxDistance || Dist < KINDA_SMALL_NUMBER)
	{
		return false;
	}
	if (FVector::DotProduct(Player->GetBaseAimRotation().Vector(), ToMe / Dist) < MinDot)
	{
		return false;
	}
	FCollisionQueryParams Params(SCENE_QUERY_STAT(SkinwalkerSight), false, Player);
	Params.AddIgnoredActor(this);
	FHitResult Hit;
	return !GetWorld()->LineTraceSingleByChannel(Hit, Eye, Eye + ToMe, ECC_Visibility, Params);
}

AHorrorCharacter* ASkinwalker::FindWatcher(const TArray<AHorrorCharacter*>& Players) const
{
	for (AHorrorCharacter* P : Players)
	{
		if (IsSeenBy(P, 3500.f, 0.93f))
		{
			return P;
		}
	}
	return nullptr;
}

void ASkinwalker::ScareWatchers(const TArray<AHorrorCharacter*>& Players, float DeltaSeconds)
{
	if (State == ESkinwalkerState::Disguised)
	{
		return;
	}
	const bool bAttacking = State == ESkinwalkerState::Hunting || State == ESkinwalkerState::Dragging;
	for (AHorrorCharacter* P : Players)
	{
		if (P->GetSurvival() && IsSeenBy(P, 4000.f, 0.8f))
		{
			P->GetSurvival()->AddSanity(-(bAttacking ? 6.f : 3.f) * DeltaSeconds);
		}
	}
}

FVector ASkinwalker::AwayFrom(const TArray<AHorrorCharacter*>& Players, float Distance) const
{
	FVector Center = FVector::ZeroVector;
	int32 Count = 0;
	for (const AHorrorCharacter* P : Players)
	{
		if (P)
		{
			Center += P->GetActorLocation();
			++Count;
		}
	}
	FVector Dir = -GetActorForwardVector();
	if (Count > 0)
	{
		Center /= Count;
		const FVector Away = (GetActorLocation() - Center).GetSafeNormal2D();
		if (!Away.IsNearlyZero())
		{
			Dir = Away;
		}
	}
	Dir = Dir.RotateAngleAxis(FMath::FRandRange(-30.f, 30.f), FVector::UpVector);
	return FarPointToward(Dir, Distance);
}

FVector ASkinwalker::FarPointToward(const FVector& Dir, float Distance) const
{
	// Если в эту сторону упирается в край карты — поворачивает, пока не найдёт простор
	static const float Turns[] = {0.f, 45.f, -45.f, 90.f, -90.f, 135.f, -135.f, 180.f};
	FVector Best = ClampToMap(GetActorLocation() + Dir * Distance);
	float BestLen = FVector::Dist2D(Best, GetActorLocation());
	for (const float Turn : Turns)
	{
		const FVector Point = ClampToMap(GetActorLocation() + Dir.RotateAngleAxis(Turn, FVector::UpVector) * Distance);
		const float Len = FVector::Dist2D(Point, GetActorLocation());
		if (Len >= Distance * 0.8f)
		{
			return Point;
		}
		if (Len > BestLen)
		{
			Best = Point;
			BestLen = Len;
		}
	}
	return Best;
}

FVector ASkinwalker::ClampToMap(const FVector& Point) const
{
	return FVector(
		FMath::Clamp(Point.X, -MapHalfSize, MapHalfSize),
		FMath::Clamp(Point.Y, -MapHalfSize, MapHalfSize),
		Point.Z);
}

// ---------------------------------------------------------------- чужие голоса

void ASkinwalker::TryMimic(const TArray<AHorrorCharacter*>& Players, float Now)
{
	NextMimicTime = Now + 2.f; // не сложилось — попробуем чуть позже
	if (State == ESkinwalkerState::Hunting || State == ESkinwalkerState::Dragging || Players.Num() == 0)
	{
		return;
	}
	float Nearest = TNumericLimits<float>::Max();
	for (const AHorrorCharacter* P : Players)
	{
		Nearest = FMath::Min(Nearest, GetDistanceTo(P));
	}
	// Из леса зовёт издалека, в облике — говорит рядом с группой
	const bool bDisguised = State == ESkinwalkerState::Disguised;
	if (bDisguised ? Nearest > 2500.f : (Nearest < 700.f || Nearest > MimicRange))
	{
		return;
	}

	AHorrorPlayerState* Who = bDisguised ? MimicSource.Get() : nullptr;
	if (Who && !Who->HasVoiceClips())
	{
		NextMimicTime = Now + 5.f; // голоса забранного пока нет — молчит
		return;
	}
	if (!Who)
	{
		TArray<AHorrorPlayerState*> Candidates;
		if (const AGameStateBase* GS = GetWorld()->GetGameState())
		{
			for (APlayerState* PS : GS->PlayerArray)
			{
				AHorrorPlayerState* HPS = Cast<AHorrorPlayerState>(PS);
				if (HPS && HPS->HasVoiceClips())
				{
					Candidates.Add(HPS);
				}
			}
		}
		if (Candidates.Num() == 0)
		{
			NextMimicTime = Now + 5.f;
			return;
		}
		Who = Candidates[FMath::RandRange(0, Candidates.Num() - 1)];
	}
	const int32 ClipId = Who->GetRandomClipId();
	UE_LOG(LogSkinwalker, Display, TEXT("Skinwalker mimics %s (clip %d, %s)"), *Who->GetPlayerName(), ClipId,
		bDisguised ? TEXT("disguised") : TEXT("from the woods"));
	MulticastMimic(Who, ClipId);
	NextMimicTime = Now + FMath::FRandRange(MimicInterval.X, MimicInterval.Y) * (bDisguised ? 0.6f : 1.f);
}

void ASkinwalker::MulticastMimic_Implementation(AHorrorPlayerState* Who, int32 ClipId)
{
	if (GetNetMode() == NM_DedicatedServer || !Who)
	{
		return;
	}
	const FVoiceClip* Clip = Who->FindClip(ClipId);
	if (!Clip)
	{
		UE_LOG(LogSkinwalker, Display, TEXT("Mimic: clip %d of %s is not here yet"), ClipId, *Who->GetPlayerName());
		return;
	}
	if (!MimicAttenuation)
	{
		MimicAttenuation = NewObject<USoundAttenuation>(this);
		FSoundAttenuationSettings& Att = MimicAttenuation->Attenuation;
		Att.bAttenuate = true;
		Att.bSpatialize = true;
		Att.AttenuationShape = EAttenuationShape::Sphere;
		Att.AttenuationShapeExtents = FVector(300.f, 0.f, 0.f);
		Att.FalloffDistance = FMath::Max(MimicRange - 300.f, 100.f);
	}
	constexpr float Pitch = 0.97f; // чуть ниже — почти незаметно, но не по себе
	USoundWave* Sound = AHorrorPlayerState::MakeSound(this, *Clip);
	USceneComponent* Mouth = DisguiseBody->IsVisible() ? DisguiseBody.Get() : MonsterBody.Get();
	UAudioComponent* Audio = UGameplayStatics::SpawnSoundAttached(Sound, Mouth, NAME_None, FVector(0.f, 0.f, 160.f),
		EAttachLocation::KeepRelativeOffset, true, 1.2f, Pitch, 0.f, MimicAttenuation);
	if (Audio)
	{
		TWeakObjectPtr<UAudioComponent> Weak = Audio;
		FTimerHandle StopHandle;
		GetWorldTimerManager().SetTimer(StopHandle, [Weak]()
		{
			if (Weak.IsValid())
			{
				Weak->Stop();
			}
		}, Clip->GetDuration() / Pitch + 0.2f, false);
	}
	UE_LOG(LogSkinwalker, Display, TEXT("Mimic: playing %s clip %d (%.1fs, audio=%d)"), *Who->GetPlayerName(), ClipId,
		Clip->GetDuration(), Audio ? 1 : 0);
}