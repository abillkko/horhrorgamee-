#include "WildAnimal.h"

#include "HorrorCharacter.h"
#include "HorrorGameState.h"
#include "Skinwalker.h"
#include "AIController.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Navigation/PathFollowingComponent.h"
#include "NavigationSystem.h"
#include "Net/UnrealNetwork.h"

namespace
{
	constexpr float AnimalMapHalfSize = 59000.f;
}

AWildAnimal::AWildAnimal()
{
	PrimaryActorTick.bCanEverTick = true;
	bReplicates = true;
	SetReplicatingMovement(true);
	SetNetUpdateFrequency(12.f);
	SetMinNetUpdateFrequency(2.f);
	SetNetCullDistanceSquared(FMath::Square(9000.f));

	AIControllerClass = AAIController::StaticClass();
	AutoPossessAI = EAutoPossessAI::PlacedInWorldOrSpawned;
	bUseControllerRotationYaw = false;

	UCapsuleComponent* Capsule = GetCapsuleComponent();
	Capsule->InitCapsuleSize(30.f, 60.f);
	// Звери не толкают игроков и не мешают машине — только земля и деревья
	Capsule->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
	Capsule->SetCollisionResponseToChannel(ECC_Vehicle, ECR_Ignore);
	Capsule->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	Capsule->SetCanEverAffectNavigation(false);

	UCharacterMovementComponent* Move = GetCharacterMovement();
	Move->bOrientRotationToMovement = true;
	Move->RotationRate = FRotator(0.f, 360.f, 0.f);
	Move->MaxWalkSpeed = 150.f;
	Move->BrakingDecelerationWalking = 600.f;

	VisualRoot = CreateDefaultSubobject<USceneComponent>(TEXT("VisualRoot"));
	VisualRoot->SetupAttachment(Capsule);
}

void AWildAnimal::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AWildAnimal, Kind);
	DOREPLIFETIME_CONDITION(AWildAnimal, DeerVariant, COND_InitialOnly);
	DOREPLIFETIME(AWildAnimal, bGrazing);
	DOREPLIFETIME(AWildAnimal, bDead);
}

void AWildAnimal::BeginPlay()
{
	Super::BeginPlay();
	const float Radius = HorrorArt::AnimalCapsuleRadius(Kind);
	const float HalfHeight = HorrorArt::AnimalCapsuleHalfHeight(Kind);
	GetCapsuleComponent()->SetCapsuleSize(Radius, HalfHeight);
	GetCharacterMovement()->MaxStepHeight = FMath::Min(45.f, HalfHeight * 0.9f);
	VisualRoot->SetRelativeLocation(FVector(0.f, 0.f, -HalfHeight));
	if (GetNetMode() != NM_DedicatedServer)
	{
		HorrorArt::BuildAnimal(this, VisualRoot, Kind, false, Parts, Rig, DeerVariant);
	}
	if (HasAuthority())
	{
		Home = GetActorLocation();
		ThinkTimer = FMath::FRandRange(0.f, 0.5f);
		NextHowlTime = GetWorld()->GetTimeSeconds() + FMath::FRandRange(30.f, 90.f);
		SetMode(FMath::RandBool() ? EMode::Graze : EMode::Wander, FMath::FRandRange(2.f, 8.f));
	}
}

float AWildAnimal::WalkSpeed() const
{
	switch (Kind)
	{
	case EAnimalKind::Rabbit: return 140.f;
	case EAnimalKind::Fox: return 170.f;
	case EAnimalKind::Wolf: return 200.f;
	case EAnimalKind::Elk: return 150.f;
	default: return 170.f;
	}
}

float AWildAnimal::RunSpeed() const
{
	switch (Kind)
	{
	case EAnimalKind::Rabbit: return 680.f;
	case EAnimalKind::Fox: return 620.f;
	case EAnimalKind::Wolf: return 700.f;
	case EAnimalKind::Elk: return 600.f;
	default: return 760.f;
	}
}

float AWildAnimal::FleeRadius() const
{
	switch (Kind)
	{
	case EAnimalKind::Rabbit: return 900.f;
	case EAnimalKind::Fox: return 1200.f;
	case EAnimalKind::Wolf: return 1500.f;
	case EAnimalKind::Elk: return 1300.f;
	default: return 1700.f;
	}
}

void AWildAnimal::Kill(const FVector& From)
{
	if (!HasAuthority() || bDead)
	{
		return;
	}
	bDead = true;
	StopMoving();
	GetCharacterMovement()->DisableMovement();
	GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
	OnRep_Dead();
	SetLifeSpan(120.f);
}

void AWildAnimal::OnRep_Dead()
{
	if (bDead && VisualRoot)
	{
		// Заваливается на бок
		VisualRoot->SetRelativeRotation(VisualRoot->GetRelativeRotation() + FRotator(0.f, 0.f, 84.f));
		VisualRoot->AddRelativeLocation(FVector(0.f, 0.f, -HorrorArt::AnimalCapsuleHalfHeight(Kind) * 0.45f));
		SetActorTickEnabled(false);
	}
}

void AWildAnimal::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (bDead)
	{
		return;
	}
	if (GetNetMode() != NM_DedicatedServer)
	{
		const APlayerController* PC = GetWorld()->GetFirstPlayerController();
		const AActor* Viewer = PC ? PC->GetViewTarget() : nullptr;
		const float Distance = Viewer ? GetDistanceTo(Viewer) : 0.f;
		AnimationTime += DeltaSeconds;
		// Не видно на экране — не анимируем (кроме совсем близких: их тень и звук рядом)
		const bool bVisible = Distance < 1500.f || WasRecentlyRendered(0.3f);
		if (bVisible && (Distance < 4000.f || (Distance < 9500.f && AnimationTime >= .09f)))
		{
			HorrorArt::AnimateAnimal(Rig, GetVelocity().Size2D(), FMath::Min(.12f, AnimationTime), bGrazing);
			AnimationTime = 0.f;
		}
		if (Distance < 1900.f)
		{
			const bool bBig = Kind == EAnimalKind::Elk || Kind == EAnimalKind::Deer;
			const FVector Feet = GetActorLocation() - FVector(0.f, 0.f, HorrorArt::AnimalCapsuleHalfHeight(Kind));
			HorrorArt::TickFootsteps(this, StepDistance, GetVelocity().Size2D(), DeltaSeconds, FMath::Max(Rig.StrideLength * 0.5f, 30.f),
				HorrorArt::AnimalStepSfx(Kind), Feet, bBig ? 0.7f : 0.4f, bBig ? 1800.f : 1200.f, Kind == EAnimalKind::Elk ? 0.85f : 1.15f);
		}
	}
	if (!HasAuthority())
	{
		return;
	}
	// Далеко от всех людей и чудовища — спит: не думает и не двигается (карта большая)
	DormantCheck -= DeltaSeconds;
	if (DormantCheck <= 0.f)
	{
		DormantCheck = FMath::FRandRange(0.8f, 1.2f);
		bool bNear = false;
		for (TActorIterator<APawn> It(GetWorld()); It && !bNear; ++It)
		{
			bNear = (It->IsA<AHorrorCharacter>() || It->IsA<ASkinwalker>())
				&& FVector::DistSquared2D(It->GetActorLocation(), GetActorLocation()) < FMath::Square(15000.f);
		}
		if (bNear == bDormant)
		{
			bDormant = !bNear;
			GetCharacterMovement()->SetComponentTickEnabled(bNear);
			if (bDormant)
			{
				StopMoving();
			}
		}
	}
	if (bDormant)
	{
		return;
	}
	// Стоит и смотрит (волк) или пасётся, подняв голову на шорох
	if ((Mode == EMode::Watch) && GetVelocity().Size2D() < 20.f)
	{
		const FRotator Want = (WatchTarget - GetActorLocation()).GetSafeNormal2D().Rotation();
		SetActorRotation(FMath::RInterpTo(GetActorRotation(), Want, DeltaSeconds, 2.f));
	}
	ThinkTimer -= DeltaSeconds;
	if (ThinkTimer <= 0.f)
	{
		ThinkTimer = FMath::FRandRange(.37f, .52f);
		Think();
	}
}

bool AWildAnimal::FindThreat(FVector& OutLocation, float& OutDistance) const
{
	OutDistance = TNumericLimits<float>::Max();
	for (TActorIterator<AHorrorCharacter> It(GetWorld()); It; ++It)
	{
		if (It->IsInCar() && Kind == EAnimalKind::Deer && It->GetDistanceTo(this) > 1050.f) continue;
		const float D = FVector::Dist2D(It->GetActorLocation(), GetActorLocation());
		if (D < OutDistance)
		{
			OutDistance = D;
			OutLocation = It->GetActorLocation();
		}
	}
	// От чудовища в его настоящем облике бегут издалека — по зверям видно, где оно
	for (TActorIterator<ASkinwalker> It(GetWorld()); It; ++It)
	{
		if (It->IsInMonsterForm())
		{
			const float D = FVector::Dist2D(It->GetActorLocation(), GetActorLocation()) * 0.5f;
			if (D < OutDistance)
			{
				OutDistance = D;
				OutLocation = It->GetActorLocation();
			}
		}
	}
	return OutDistance < TNumericLimits<float>::Max();
}

void AWildAnimal::Scare(const FVector& From)
{
	if (!HasAuthority())
	{
		return;
	}
	WatchTarget = From;
	SetMode(EMode::Flee, FMath::FRandRange(5.f, 8.f));
	const FVector Away = (GetActorLocation() - From).GetSafeNormal2D();
	Home = ClampToMap(GetActorLocation() + Away * 3000.f);
	MoveTo(Home, 200.f);
}

void AWildAnimal::SetMode(EMode NewMode, float Duration)
{
	Mode = NewMode;
	ModeUntil = GetWorld()->GetTimeSeconds() + Duration;
	bGrazing = NewMode == EMode::Graze;
	GetCharacterMovement()->MaxWalkSpeed = NewMode == EMode::Flee ? RunSpeed() : WalkSpeed();
	if (NewMode == EMode::Graze || NewMode == EMode::Watch)
	{
		StopMoving();
	}
}

void AWildAnimal::Think()
{
	const float Now = GetWorld()->GetTimeSeconds();
	FVector Threat;
	float ThreatDist = 0.f;
	const bool bThreat = FindThreat(Threat, ThreatDist);

	// Опасность рядом — бежать
	if (bThreat && ThreatDist < FleeRadius())
	{
		if (Mode != EMode::Flee || Now > ModeUntil - 2.f)
		{
			WatchTarget = Threat;
			SetMode(EMode::Flee, FMath::FRandRange(4.f, 7.f));
			const FVector Away = (GetActorLocation() - Threat).GetSafeNormal2D()
				.RotateAngleAxis(FMath::FRandRange(-35.f, 35.f), FVector::UpVector);
			const FVector Goal = ClampToMap(GetActorLocation() + Away * 2800.f);
			MoveTo(Goal, 200.f);
			Home = Goal; // на новом месте и останется
		}
		return;
	}

	// A herd lifts its heads together before bolting. The impostor stays behind.
	if (Kind == EAnimalKind::Deer && bThreat && ThreatDist < 2650.f && Mode != EMode::Flee)
	{
		WatchTarget = Threat;
		if (Mode != EMode::Watch) SetMode(EMode::Watch, 3.f);
		return;
	}
	// Волки: увидели людей издали — встают и смотрят, иногда воют
	if (Kind == EAnimalKind::Wolf && bThreat && ThreatDist < 3500.f)
	{
		if (Mode != EMode::Watch)
		{
			WatchTarget = Threat;
			SetMode(EMode::Watch, FMath::FRandRange(8.f, 16.f));
		}
		WatchTarget = Threat;
		if (Now >= NextHowlTime)
		{
			NextHowlTime = Now + FMath::FRandRange(45.f, 100.f);
			if (AHorrorGameState* Story = GetWorld()->GetGameState<AHorrorGameState>())
			{
				Story->MulticastSfx(ESfx::Howl, GetActorLocation(), false, 1.f, 9000.f);
			}
		}
		if (Now < ModeUntil)
		{
			return;
		}
	}

	if (Now < ModeUntil)
	{
		return;
	}
	// Сменить занятие: пощипать мох или перейти на новое место
	if (Mode != EMode::Graze && FMath::FRand() < (Kind == EAnimalKind::Wolf ? 0.25f : 0.55f))
	{
		SetMode(EMode::Graze, FMath::FRandRange(4.f, 12.f));
		return;
	}
	SetMode(EMode::Wander, FMath::FRandRange(6.f, 12.f));
	const float Range = Kind == EAnimalKind::Deer ? 420.f : (Kind == EAnimalKind::Rabbit ? 700.f : 1500.f);
	const FVector Dir = FRotator(0.f, FMath::FRandRange(0.f, 360.f), 0.f).Vector();
	MoveTo(ClampToMap(Home + Dir * FMath::FRandRange(Range * 0.3f, Range)), 120.f);
}

void AWildAnimal::MoveTo(const FVector& Goal, float AcceptRadius)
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
	if (AI->MoveToLocation(Dest, AcceptRadius, false, true, false, true, nullptr, true) == EPathFollowingRequestResult::Failed)
	{
		AI->MoveToLocation(Dest, AcceptRadius, false, false, false, true, nullptr, true);
	}
}

void AWildAnimal::StopMoving()
{
	if (AAIController* AI = Cast<AAIController>(GetController()))
	{
		AI->StopMovement();
	}
}

FVector AWildAnimal::ClampToMap(const FVector& Point) const
{
	return FVector(FMath::Clamp(Point.X, -AnimalMapHalfSize, AnimalMapHalfSize), FMath::Clamp(Point.Y, -AnimalMapHalfSize, AnimalMapHalfSize), Point.Z);
}
