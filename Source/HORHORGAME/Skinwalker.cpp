#include "Skinwalker.h"

#include "HorrorCharacter.h"
#include "HorrorGameMode.h"
#include "HorrorGameState.h"
#include "HorrorPlayerState.h"
#include "StoryActors.h"
#include "SurvivalComponent.h"
#include "WildAnimal.h"
#include "AIController.h"
#include "Components/CapsuleComponent.h"
#include "Components/PointLightComponent.h"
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
	constexpr float SkinwalkerMapHalfSize = 16000.f; // дальше — горы по краю карты
	constexpr float TransformFxTime = 0.9f;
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
		USceneComponent* Comp = CreateDefaultSubobject<USceneComponent>(Name);
		Comp->SetupAttachment(GetCapsuleComponent());
		Comp->SetRelativeLocation(FVector(0.f, 0.f, -CapsuleHalfHeight));
		return Comp;
	};
	MonsterBody = MakeBody(TEXT("MonsterRoot"));
	DisguiseBody = MakeBody(TEXT("DisguiseRoot"));
	DisguiseBody->SetVisibility(false, true);
	// Модели грузятся в BeginPlay (см. HorrorCharacter)
	MonsterMesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(TEXT("/Game/Environment/Meshes/SM_Skinwalker.SM_Skinwalker")));
	DisguiseMesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(TEXT("/Game/Environment/Meshes/SM_Player.SM_Player")));

	AnimalRoot = CreateDefaultSubobject<USceneComponent>(TEXT("AnimalRoot"));
	AnimalRoot->SetupAttachment(GetCapsuleComponent());
	AnimalRoot->SetRelativeLocation(FVector(0.f, 0.f, -CapsuleHalfHeight));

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

	BurnLight = CreateDefaultSubobject<UPointLightComponent>(TEXT("BurnLight"));
	BurnLight->SetupAttachment(GetCapsuleComponent());
	BurnLight->IntensityUnits = ELightUnits::Candelas;
	BurnLight->Intensity = 150.f;
	BurnLight->AttenuationRadius = 1800.f;
	BurnLight->LightColor = FColor(255, 110, 40);
	BurnLight->SetCastShadows(false);
	BurnLight->SetVisibility(false);
}

void ASkinwalker::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ASkinwalker, State);
	DOREPLIFETIME(ASkinwalker, DisguiseColor);
	DOREPLIFETIME(ASkinwalker, AnimalKind);
	DOREPLIFETIME(ASkinwalker, BeamTicks);
	DOREPLIFETIME(ASkinwalker, Victim);
}

void ASkinwalker::BeginPlay()
{
	Super::BeginPlay();
	BuildBodies();
	TwitchTimer = FMath::FRandRange(4.f, 9.f);
	if (HasAuthority())
	{
		const float Now = GetWorld()->GetTimeSeconds();
		NextHuntTime = Now + HuntStartDelay;
		const bool bTest = FString(FCommandLine::Get()).Contains(TEXT("-SkinwalkerTest"));
		NextMimicTime = Now + (bTest ? 6.f : 30.f);
		NextAnimalTime = Now + FMath::FRandRange(13.f, 22.f);
		NextKnockTime = Now + 20.f;
		NextWailTime = Now + FMath::FRandRange(30.f, 50.f);
		UE_LOG(LogSkinwalker, Display, TEXT("Skinwalker spawned at %s, hunt in %.0fs"),
			*GetActorLocation().ToCompactString(), HuntStartDelay);
	}
	ApplyAppearance();
}

void ASkinwalker::BuildBodies()
{
	if (GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	auto Make = [this](USceneComponent* Root, TArrayView<const FRigJointDesc> Layout, FHumanAnim& Anim, TSoftObjectPtr<UStaticMesh>& Whole)
	{
		if (HorrorRig::Build(this, Root, Layout, Anim.Rig, BodyParts))
		{
			Anim.Bind();
		}
		else if (UStaticMesh* Mesh = Whole.LoadSynchronous())
		{
			UStaticMeshComponent* Comp = HorrorArt::AddMesh(this, Root, Mesh, FVector::ZeroVector, FRotator::ZeroRotator, false, &BodyParts);
			Comp->SetCastShadow(true);
			Anim.Rig.Meshes.Add(Comp);
		}
	};
	Make(MonsterBody, MakeArrayView(RigLayout::Skinwalker), MonsterAnim, MonsterMesh);
	Make(DisguiseBody, MakeArrayView(RigLayout::Player), DisguiseAnim, DisguiseMesh);
	DisguiseBody->SetVisibility(false, true);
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

bool ASkinwalker::WaitOnTrail(const FVector& Location, const FVector& Facing)
{
	if (!HasAuthority() || (State != ESkinwalkerState::Stalking && State != ESkinwalkerState::AnimalForm
		&& State != ESkinwalkerState::Fleeing)) return false;
	for (const auto* P : GetPrey())
	{
		if (FVector::Dist2D(P->GetActorLocation(), Location) < 2600.f || IsSeenBy(P, 3500.f, .8f)) return false;
	}
	if (!TeleportTo(Location, Facing.Rotation())) return false;
	StopMoving();
	BecomeAnimal(EAnimalKind::Deer);
	bWaitingOnTrail = true;
	AnimalUntil = GetWorld()->GetTimeSeconds() + 100.f;
	NextHuntTime = FMath::Max(NextHuntTime, GetWorld()->GetTimeSeconds() + 18.f);
	return true;
}

void ASkinwalker::StartAnimalForm(EAnimalKind Kind)
{
	BecomeAnimal(Kind == EAnimalKind::None ? EAnimalKind::Deer : Kind);
}

AHorrorGameState* ASkinwalker::GetStory() const
{
	return GetWorld() ? GetWorld()->GetGameState<AHorrorGameState>() : nullptr;
}

ACabin* ASkinwalker::GetCabin() const
{
	if (!CachedCabin.IsValid())
	{
		for (TActorIterator<ACabin> It(GetWorld()); It; ++It)
		{
			CachedCabin = *It;
			break;
		}
	}
	return CachedCabin.Get();
}

// ---------------------------------------------------------------- внешний вид

void ASkinwalker::OnRep_Appearance()
{
	ApplyAppearance();
}

void ASkinwalker::RebuildAnimal()
{
	for (USceneComponent* Part : AnimalParts)
	{
		if (Part)
		{
			Part->DestroyComponent();
		}
	}
	AnimalParts.Reset();
	AnimalRig = FAnimalRig();
	BuiltAnimal = AnimalKind;
	if (AnimalKind != EAnimalKind::None)
	{
		HorrorArt::BuildAnimal(this, AnimalRoot, AnimalKind, true, AnimalParts, AnimalRig);
	}
}

void ASkinwalker::ApplyAppearance()
{
	const bool bDisguised = State == ESkinwalkerState::Disguised && DisguiseColor != INDEX_NONE;
	const bool bAnimal = State == ESkinwalkerState::AnimalForm && AnimalKind != EAnimalKind::None;
	if (bAnimal && AnimalKind != BuiltAnimal && GetNetMode() != NM_DedicatedServer)
	{
		RebuildAnimal();
	}
	MonsterBody->SetVisibility(!bDisguised && !bAnimal, true);
	DisguiseBody->SetVisibility(bDisguised, true);
	AnimalRoot->SetVisibility(bAnimal, true);
	Flashlight->SetVisibility(bDisguised);
	if (bDisguised)
	{
		if (!DisguiseMaterial)
		{
			DisguiseMaterial = HorrorRig::MakeSlotMaterial(this, DisguiseAnim.Rig, TEXT("MI_Parka"));
		}
		if (DisguiseMaterial)
		{
			DisguiseMaterial->SetVectorParameterValue(TEXT("Tint"), AHorrorPlayerState::GetParkaColor(DisguiseColor));
		}
	}
	if (State == ESkinwalkerState::Dying && DeathStart < 0.f)
	{
		DeathStart = GetWorld()->GetTimeSeconds();
		BurnLight->SetVisibility(true);
	}
}

void ASkinwalker::MulticastTransformFx_Implementation(bool bIntoAnimal)
{
	if (GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	TransformFxStart = GetWorld()->GetTimeSeconds();
	bFxIntoAnimal = bIntoAnimal;
	if (bIntoAnimal && AnimalKind != EAnimalKind::None && AnimalKind != BuiltAnimal)
	{
		RebuildAnimal();
	}
	HorrorArt::PlaySfx(this, ESfx::Transform, GetActorLocation(), false, 1.f, 3500.f);
}

void ASkinwalker::UpdateVisuals(float DeltaSeconds)
{
	const float Time = GetWorld()->GetTimeSeconds();
	const float Speed = GetVelocity().Size2D();

	// Превращение: тело чудовища вырастает из зверя (или съёживается в него), всё трясётся
	const float FxT = (Time - TransformFxStart) / TransformFxTime;
	if (FxT >= 0.f && FxT < 1.f)
	{
		bFxActive = true;
		const float Grow = bFxIntoAnimal ? 1.f - FxT : FxT;
		const float Shake = (1.f - FMath::Abs(FxT * 2.f - 1.f)) * 18.f;
		MonsterBody->SetVisibility(true, true);
		DisguiseBody->SetVisibility(false, true);
		MonsterBody->SetRelativeScale3D(FVector(FMath::Lerp(0.3f, 1.f, Grow), FMath::Lerp(0.3f, 1.f, Grow), FMath::Lerp(0.15f, 1.f, Grow)));
		MonsterBody->SetRelativeRotation(FRotator(FMath::FRandRange(-Shake, Shake), FMath::FRandRange(-Shake, Shake), FMath::FRandRange(-Shake, Shake)));
		AnimalRoot->SetVisibility(BuiltAnimal != EAnimalKind::None, true);
		AnimalRoot->SetRelativeScale3D(FVector(FMath::Lerp(1.f, 0.1f, Grow)));
		return;
	}
	if (bFxActive)
	{
		bFxActive = false;
		MonsterBody->SetRelativeScale3D(FVector::OneVector);
		AnimalRoot->SetRelativeScale3D(FVector::OneVector);
		ApplyAppearance();
	}

	if (State == ESkinwalkerState::Dying && DeathStart >= 0.f)
	{
		// Горит, корчится и уходит под снег
		const float T = Time - DeathStart;
		const float Shake = FMath::Max(0.f, 25.f - T * 4.f);
		MonsterBody->SetVisibility(true, true);
		FHumanPoseInput Pose;
		Pose.bMonster = true;
		Pose.Rage = 1.f;
		Pose.JawOpen = 1.f;
		MonsterAnim.Animate(Pose, DeltaSeconds);
		MonsterBody->SetRelativeLocationAndRotation(FVector(0.f, 0.f, -CapsuleHalfHeight - T * T * 6.f),
			FRotator(FMath::FRandRange(-Shake, Shake) - FMath::Min(T * 15.f, 70.f), FMath::FRandRange(-Shake, Shake), FMath::FRandRange(-Shake, Shake)));
		BurnLight->SetIntensity(150.f * (0.7f + 0.3f * FMath::PerlinNoise1D(Time * 6.f)) * FMath::Max(0.f, 1.f - T / 6.f));
		return;
	}

	// Шаги: копыта чудовища, человеческие в чужой куртке, звериные в шкуре зверя
	{
		const FVector Feet = GetActorLocation() - FVector(0.f, 0.f, CapsuleHalfHeight);
		if (State == ESkinwalkerState::Disguised)
		{
			HorrorArt::TickFootsteps(this, StepDistance, Speed, DeltaSeconds, 80.f, ESfx::StepSnow, Feet, 0.55f, 1800.f);
		}
		else if (State == ESkinwalkerState::AnimalForm && BuiltAnimal != EAnimalKind::None)
		{
			const bool bBig = BuiltAnimal == EAnimalKind::Elk || BuiltAnimal == EAnimalKind::Deer;
			HorrorArt::TickFootsteps(this, StepDistance, Speed, DeltaSeconds, FMath::Max(AnimalRig.StrideLength * 0.5f, 30.f),
				HorrorArt::AnimalStepSfx(BuiltAnimal), Feet, bBig ? 0.8f : 0.5f, 2000.f, bBig ? 1.1f : 1.2f);
		}
		else
		{
			HorrorArt::TickFootsteps(this, StepDistance, Speed, DeltaSeconds, 150.f, ESfx::StepHoof, Feet, 1.f, 2800.f, 0.8f);
		}
	}

	// Ярость и раскрытая пасть: в атаке, когда тащит жертву
	const bool bAttack = State == ESkinwalkerState::Hunting || State == ESkinwalkerState::Dragging;
	RageLevel = FMath::FInterpTo(RageLevel, State == ESkinwalkerState::Hunting ? 1.f : 0.f, DeltaSeconds, 3.f);
	const bool bCalling = Time < SpeakingUntil;
	const float JawWant = bCalling ? .28f + .26f * FMath::Sin(Time*21.f) : bAttack ? 0.35f + 0.65f * FMath::Max(0.f, FMath::Sin(Time * 11.f)) : 0.05f;
	JawLevel = FMath::FInterpTo(JawLevel, JawWant, DeltaSeconds, 12.f);

	if (MonsterBody->IsVisible())
	{
		if (MonsterAnim.IsBuilt())
		{
			FHumanPoseInput Pose;
			Pose.bMonster = true;
			Pose.Speed = Speed;
			Pose.Rage = RageLevel;
			Pose.JawOpen = JawLevel;
			Pose.bDragVictim = State == ESkinwalkerState::Dragging;
			Pose.bInAir = GetCharacterMovement()->IsFalling();
			MonsterAnim.Animate(Pose, DeltaSeconds);
			MonsterBody->SetRelativeLocationAndRotation(FVector(0.f, 0.f, -CapsuleHalfHeight), FRotator::ZeroRotator);
		}
		else
		{
			// Цельная модель: на бегу наклоняется вперёд и дёргается из стороны в сторону
			const float Lean = FMath::GetMappedRangeValueClamped(FVector2D(0.f, HuntSpeed), FVector2D(0.f, 22.f), Speed);
			const float Bob = FMath::Abs(FMath::Sin(Time * 8.f)) * FMath::Min(Speed, HuntSpeed) * 0.015f;
			MonsterBody->SetRelativeLocationAndRotation(
				FVector(0.f, 0.f, -CapsuleHalfHeight + Bob),
				FRotator(-Lean, 0.f, FMath::Sin(Time * 8.f) * Speed * 0.006f));
		}
	}

	if (DisguiseBody->IsVisible())
	{
		// Почти как человек: но иногда голова резко заваливается набок
		TwitchTimer -= DeltaSeconds;
		const bool bTwitch = TwitchTimer < 0.3f;
		if (TwitchTimer <= 0.f)
		{
			TwitchTimer = FMath::FRandRange(5.f, 11.f);
		}
		if (DisguiseAnim.IsBuilt())
		{
			FHumanPoseInput Pose;
			Pose.Speed = Speed;
			Pose.Twitch = bTwitch ? 1.f : 0.f;
			Pose.bInAir = GetCharacterMovement()->IsFalling();
			DisguiseAnim.Animate(Pose, DeltaSeconds);
		}
		else
		{
			DisguiseBody->SetRelativeRotation(FRotator(0.f, 0.f, bTwitch ? 22.f : 0.f));
		}

		FlickerTimer -= DeltaSeconds;
		Flashlight->SetVisibility(FlickerTimer > 0.15f);
		if (FlickerTimer <= 0.f)
		{
			FlickerTimer = FMath::FRandRange(3.f, 9.f);
		}
		Flashlight->SetWorldRotation(GetActorRotation() + FRotator(-10.f, 0.f, 0.f));
	}

	if (State == ESkinwalkerState::AnimalForm && AnimalRig.Root)
	{
		HorrorArt::AnimateAnimal(AnimalRig, Speed, DeltaSeconds, false);
		// Зверь, да не совсем: голова иногда выворачивается набок
		TwitchTimer -= DeltaSeconds;
		if (AnimalRig.Neck)
		{
			const FRotator R = AnimalRig.Neck->GetRelativeRotation();
			AnimalRig.Neck->SetRelativeRotation(FRotator(R.Pitch + (bCalling ? 9.f : 0.f), R.Yaw,
				BeamTicks ? -8.f*BeamTicks : bCalling ? -32.f + 3.f*FMath::Sin(Time*16.f) : (TwitchTimer < 0.35f ? 75.f : 0.f)));
		}
		if (TwitchTimer <= 0.f)
		{
			TwitchTimer = FMath::FRandRange(4.f, 9.f);
		}
	}
}

// ---------------------------------------------------------------- Tick / мозг

void ASkinwalker::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (GetNetMode() != NM_DedicatedServer)
	{
		UpdateVisuals(DeltaSeconds);
	}

	if (!HasAuthority() || State == ESkinwalkerState::Dying)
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
	const bool bPretending = State == ESkinwalkerState::Disguised || State == ESkinwalkerState::AnimalForm;
	if (bPretending && GetVelocity().Size2D() < 20.f)
	{
		const AHorrorCharacter* Nearest = nullptr;
		float Best = State == ESkinwalkerState::AnimalForm ? 4000.f : 1200.f;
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
		StopMoving();
		return;
	}
	UpdateSounds(Prey, Now);

	// Огонь: с факелом рядом он не нападает и бросает добычу
	const bool bAttacking = State == ESkinwalkerState::Hunting || State == ESkinwalkerState::Dragging;
	if (bAttacking && FindTorchBearer(Prey, 500.f))
	{
		UE_LOG(LogSkinwalker, Display, TEXT("Skinwalker scared off by a torch"));
		Retreat();
		return;
	}

	switch (State)
	{
	case ESkinwalkerState::Stalking:
	{
		AHorrorCharacter* T = PickTarget(Prey);
		Target = T;
		if (bRage && Now >= RageReadyTime)
		{
			if (AHorrorCharacter* Nearest = NearestReachable(Prey))
			{
				Target = Nearest;
				SetState(ESkinwalkerState::Hunting);
				break;
			}
		}
		if (Now >= NextHuntTime && IsReachable(T) && GetIsolation(T, Prey) > IsolationDistance)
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
		if (Now >= NextAnimalTime && StateTime > 6.f)
		{
			BecomeAnimal(bFirstAnimal ? EAnimalKind::Deer : PickAnimal()); // никто не смотрит — оборачивается зверем
			break;
		}
		Movement->MaxWalkSpeed = StalkSpeed;
		const float Wave = FMath::Sin(Now * 0.15f + GetUniqueID() * 0.37f);
		const FVector Behind = T->GetActorLocation() - T->GetActorForwardVector() * StalkDistance
			+ T->GetActorRightVector() * Wave * 1500.f;
		MoveToPoint(KeepOutOfCabin(ClampToMap(Behind)), 400.f);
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
		if (Now < HuntPauseUntil)
		{
			StopMoving(); // ещё сбрасывает звериную шкуру
			break;
		}
		Movement->MaxWalkSpeed = HuntSpeed;
		if (!IsReachable(T))
		{
			SetState(ESkinwalkerState::Stalking); // заперлись в машине или у огня — ждёт дальше
			break;
		}
		const bool bGaveUp = bRage ? StateTime > 45.f
			: ((StateTime > 2.f && GetIsolation(T, Prey) < RegroupDistance) || StateTime > 45.f);
		if (bGaveUp)
		{
			Retreat(); // жертва вернулась к своим или убежала
			break;
		}
		const FVector Delta = T->GetActorLocation() - GetActorLocation();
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
		const bool bStrike = (Now >= NextHuntTime && GetIsolation(T, Prey) > IsolationDistance) || (bRage && Now >= RageReadyTime);
		if (bStrike && IsReachable(T))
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
			StopMoving();
		}
		else
		{
			const FVector Offset = FRotator(0.f, GetUniqueID() % 360, 0.f).Vector() * 600.f;
			MoveToPoint(KeepOutOfCabin(Center + Offset), 250.f);
		}
		break;
	}

	case ESkinwalkerState::AnimalForm:
	{
		AHorrorCharacter* T = PickTarget(Prey);
		Target = T;
		Movement->MaxWalkSpeed = AnimalSpeed;
		if (AnimalKind == EAnimalKind::Deer)
		{
			int32 Beams = 0;
			float Closest = TNumericLimits<float>::Max();
			for (const AHorrorCharacter* P : Prey)
			{
				Closest = FMath::Min(Closest, GetDistanceTo(P));
				if (P->HasBeam() && IsSeenBy(P, 2550.f, .967f)) ++Beams;
			}
			if (bWaitingOnTrail && Closest > 2450.f && Now < AnimalUntil && !bRage)
			{
				StopMoving();
				break;
			}
			bWaitingOnTrail = false;
			if (Beams >= 2 && !bRage)
			{
				++BeamTicks;
				StopMoving();
				if (BeamTicks == 1)
				{
					if (AHorrorGameState* Story = GetStory())
						Story->MulticastSfx(ESfx::Growl, GetActorLocation(), false, .68f, 3600.f);
				}
				if (BeamTicks >= 8)
				{
					for (AHorrorCharacter* P : Prey)
						if (P->GetSurvival() && GetDistanceTo(P) < 2700.f) P->GetSurvival()->AddSanity(6.f);
					Retreat();
				}
				break;
			}
			BeamTicks = 0;
		}

		// Подошли посмотреть на «ручного» зверя
		AHorrorCharacter* Close = nullptr;
		float CloseDist = 450.f;
		for (AHorrorCharacter* P : Prey)
		{
			const float D = GetDistanceTo(P);
			if (D < CloseDist)
			{
				CloseDist = D;
				Close = P;
			}
		}
		if (Close)
		{
			if (IsReachable(Close) && GetIsolation(Close, Prey) > RegroupDistance && Now >= NextHuntTime - 20.f)
			{
				RevealAndHunt(Close); // один на один — сбрасывает шкуру и хватает
			}
			else
			{
				UE_LOG(LogSkinwalker, Display, TEXT("Skinwalker animal exposed by %s"), *GetNameSafe(Close));
				for (AHorrorCharacter* P : Prey)
				{
					if (P->GetSurvival() && GetDistanceTo(P) < 2500.f)
					{
						P->GetSurvival()->AddSanity(-15.f);
					}
				}
				Retreat();
			}
			break;
		}
		if (bRage && Now >= RageReadyTime)
		{
			if (AHorrorCharacter* Nearest = NearestReachable(Prey))
			{
				RevealAndHunt(Nearest);
				break;
			}
		}
		if ((AnimalKind != EAnimalKind::Deer || bDeerWarned) && Now >= NextHuntTime && IsReachable(T) && GetIsolation(T, Prey) > IsolationDistance && GetDistanceTo(T) < 3500.f)
		{
			RevealAndHunt(T);
			break;
		}
		if (Now >= AnimalUntil && !FindWatcher(Prey))
		{
			LeaveAnimalForm(false);
			NextAnimalTime = Now + FMath::FRandRange(AnimalFormInterval.X, AnimalFormInterval.Y);
			SetState(ESkinwalkerState::Stalking);
			break;
		}
		// Держится на виду, но не слишком близко: стоит и смотрит
		const float D = GetDistanceTo(T);
		if (AnimalKind == EAnimalKind::Deer && !bDeerWarned && D < 2450.f)
		{
			bDeerWarned = true;
			NextHuntTime = FMath::Max(NextHuntTime, Now + 7.f);
			StopMoving();
			ScareAnimals(2400.f);
			if (AHorrorGameState* Story = GetStory())
			{
				Story->MulticastSfx(ESfx::Crack, GetActorLocation(), false, .87f, 3800.f);
				Story->MulticastSfx(ESfx::Dread, GetActorLocation(), false, .72f, 4500.f);
			}
			NextMimicTime = Now + 3.f;
			LureUntil = Now + 7.f;
		}
		if (Now < LureUntil)
		{
			StopMoving();
		}
		else if (D > 2450.f)
		{
			const FVector Dir = (GetActorLocation() - T->GetActorLocation()).GetSafeNormal2D().RotateAngleAxis(FMath::FRandRange(-25.f, 25.f), FVector::UpVector);
			MoveToPoint(ClampToMap(T->GetActorLocation() + Dir * 1800.f), 300.f);
		}
		else if (D < 1100.f)
		{
			StopMoving();
		}
		else if (Now >= NextWanderTime)
		{
			NextWanderTime = Now + FMath::FRandRange(4.f, 9.f);
			if (FMath::RandBool())
			{
				StopMoving();
			}
			else
			{
				WanderGoal = GetActorLocation() + FRotator(0.f, FMath::FRandRange(0.f, 360.f), 0.f).Vector() * 400.f;
				MoveToPoint(ClampToMap(WanderGoal), 100.f);
			}
		}
		break;
	}

	case ESkinwalkerState::Dying:
		break;
	}

	ScareWatchers(Prey, 0.25f);
	if (Now >= NextMimicTime)
	{
		TryMimic(Prey, Now);
	}
	TryKnock(Prey, Now);
}

void ASkinwalker::SetState(ESkinwalkerState NewState)
{
	if (State != NewState)
	{
		UE_LOG(LogSkinwalker, Display, TEXT("Skinwalker: %s -> %s"),
			*UEnum::GetValueAsString(State), *UEnum::GetValueAsString(NewState));
	}
	// Бросился на жертву — визг (из звериной шкуры он кричит сам, в LeaveAnimalForm)
	if (NewState == ESkinwalkerState::Hunting && State != ESkinwalkerState::Hunting && State != ESkinwalkerState::AnimalForm)
	{
		if (AHorrorGameState* Story = GetStory())
		{
			Story->MulticastSfx(ESfx::Scream, GetActorLocation(), false, 1.3f, 6000.f);
		}
		NextGrowlTime = GetWorld()->GetTimeSeconds() + 3.f;
	}
	State = NewState;
	StateTime = 0.f;
	ApplyAppearance();
}

void ASkinwalker::UpdateSounds(const TArray<AHorrorCharacter*>& Prey, float Now)
{
	AHorrorGameState* Story = GetStory();
	if (!Story)
	{
		return;
	}
	float Nearest = TNumericLimits<float>::Max();
	for (const AHorrorCharacter* P : Prey)
	{
		Nearest = FMath::Min(Nearest, GetDistanceTo(P));
	}
	// Гонится или тащит — хрипит и щёлкает горлом совсем рядом
	if ((State == ESkinwalkerState::Hunting || State == ESkinwalkerState::Dragging) && Now >= NextGrowlTime && Nearest < 2000.f)
	{
		Story->MulticastSfx(ESfx::Growl, GetActorLocation(), false, 1.1f, 2600.f);
		NextGrowlTime = Now + FMath::FRandRange(2.5f, 4.5f);
	}
	// Ночью из темноты доносится плач — будто кто-то зовёт на помощь
	const bool bDark = Story->Stage >= EStoryStage::FindCabin && Story->Stage <= EStoryStage::Lair;
	if (bDark && State == ESkinwalkerState::Stalking && Now >= NextWailTime && Nearest > 2500.f)
	{
		Story->MulticastSfx(ESfx::Wail, GetActorLocation(), false, 1.3f, 15000.f);
		NextWailTime = Now + FMath::FRandRange(40.f, 80.f);
	}
}

EAnimalKind ASkinwalker::PickAnimal() const
{
	const float Roll = FMath::FRand();
	if (Roll < 0.57f) return EAnimalKind::Deer;
	if (Roll < 0.72f) return EAnimalKind::Wolf;
	if (Roll < 0.83f) return EAnimalKind::Fox;
	if (Roll < 0.88f) return EAnimalKind::Elk;
	return EAnimalKind::Rabbit;
}

void ASkinwalker::BecomeAnimal(EAnimalKind Kind)
{
	const float Now = GetWorld()->GetTimeSeconds();
	AnimalKind = Kind;
	BeamTicks = 0;
	bWaitingOnTrail = false;
	bFirstAnimal = false;
	bDeerWarned = false;
	LureUntil = 0.f;
	AnimalUntil = Now + FMath::FRandRange(AnimalFormDuration.X, AnimalFormDuration.Y);
	NextWanderTime = Now + 2.f;
	UE_LOG(LogSkinwalker, Display, TEXT("Skinwalker turns into %s"), *HorrorArt::AnimalName(Kind));
	MulticastTransformFx(true);
	SetState(ESkinwalkerState::AnimalForm);
}

void ASkinwalker::LeaveAnimalForm(bool bScream)
{
	if (State != ESkinwalkerState::AnimalForm && AnimalKind == EAnimalKind::None)
	{
		return;
	}
	AnimalKind = EAnimalKind::None;
	BeamTicks = 0;
	bWaitingOnTrail = false;
	MulticastTransformFx(false);
	if (bScream)
	{
		if (AHorrorGameState* Story = GetStory())
		{
			Story->MulticastSfx(ESfx::Scream, GetActorLocation(), false, 1.3f, 6000.f);
		}
		ScareAnimals(4000.f);
	}
}

void ASkinwalker::RevealAndHunt(AHorrorCharacter* Player)
{
	UE_LOG(LogSkinwalker, Display, TEXT("Skinwalker drops the animal skin and hunts %s"), *GetNameSafe(Player));
	LeaveAnimalForm(true);
	Target = Player;
	HuntPauseUntil = GetWorld()->GetTimeSeconds() + TransformFxTime * 0.8f;
	SetState(ESkinwalkerState::Hunting);
}

void ASkinwalker::Retreat()
{
	DropVictim();
	if (State == ESkinwalkerState::AnimalForm)
	{
		LeaveAnimalForm(true);
	}
	DisguiseColor = INDEX_NONE; // раскрыт — облик потерян
	MimicSource = nullptr;
	Target = nullptr;
	const float Now = GetWorld()->GetTimeSeconds();
	NextHuntTime = Now + HuntCooldown;
	RageReadyTime = Now + 15.f;
	NextAnimalTime = FMath::Max(NextAnimalTime, Now + 20.f);
	SetState(ESkinwalkerState::Fleeing);
}

void ASkinwalker::FleeToWoods(float HuntDelay)
{
	if (State == ESkinwalkerState::Dying)
	{
		return;
	}
	Retreat();
	AllowHuntAfter(HuntDelay);
}

void ASkinwalker::Die()
{
	if (!HasAuthority() || State == ESkinwalkerState::Dying)
	{
		return;
	}
	UE_LOG(LogSkinwalker, Display, TEXT("Skinwalker dies"));
	DropVictim();
	AnimalKind = EAnimalKind::None;
	BeamTicks = 0;
	bWaitingOnTrail = false;
	DisguiseColor = INDEX_NONE;
	SetState(ESkinwalkerState::Dying);
	StopMoving();
	GetCharacterMovement()->DisableMovement();
	SetActorEnableCollision(false);
	if (AHorrorGameState* Story = GetStory())
	{
		Story->MulticastSfx(ESfx::DeathScream, GetActorLocation(), false, 1.6f, 20000.f);
	}
	ScareAnimals(8000.f);
	SetLifeSpan(7.f);
}

void ASkinwalker::Grab(AHorrorCharacter* Player)
{
	if (!Player || Player->GetSurvivorState() == ESurvivorState::Dragged || !IsReachable(Player))
	{
		return;
	}
	if (State == ESkinwalkerState::AnimalForm)
	{
		LeaveAnimalForm(true);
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
		// Отбиться можно только вдвоём (или с огнём): товарищ рядом или напали не на тебя
		if (Dist < 350.f && (Target.Get() != Who || GetIsolation(Who, Prey) < 700.f || Who->HasTorch()))
		{
			Retreat();
			return true;
		}
		break;

	case ESkinwalkerState::Disguised:
	case ESkinwalkerState::AnimalForm:
		if (Dist < (State == ESkinwalkerState::AnimalForm ? 420.f : 350.f))
		{
			if (GetIsolation(Who, Prey) > RegroupDistance && IsReachable(Who))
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

void ASkinwalker::StopMoving()
{
	if (AAIController* AI = Cast<AAIController>(GetController()))
	{
		AI->StopMovement();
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

bool ASkinwalker::IsReachable(const AHorrorCharacter* Player) const
{
	if (!Player || Player->IsInCar() || Player->HasTorch())
	{
		return false;
	}
	const ACabin* Cabin = GetCabin();
	return !(Cabin && Cabin->IsWarmInside(Player->GetActorLocation()));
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
		if (!IsReachable(P))
		{
			Score -= 1.0e6f; // в машине, у огня или с факелом его не достать
		}
		if (Score > BestScore)
		{
			BestScore = Score;
			Best = P;
		}
	}
	return Best;
}

AHorrorCharacter* ASkinwalker::NearestReachable(const TArray<AHorrorCharacter*>& Players) const
{
	AHorrorCharacter* Best = nullptr;
	float BestDist = TNumericLimits<float>::Max();
	for (AHorrorCharacter* P : Players)
	{
		const float D = GetDistanceTo(P);
		if (IsReachable(P) && D < BestDist)
		{
			BestDist = D;
			Best = P;
		}
	}
	return Best;
}

AHorrorCharacter* ASkinwalker::FindTorchBearer(const TArray<AHorrorCharacter*>& Players, float Radius) const
{
	for (AHorrorCharacter* P : Players)
	{
		if (P->HasTorch() && GetDistanceTo(P) < Radius)
		{
			return P;
		}
	}
	return nullptr;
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
	if (State == ESkinwalkerState::Disguised || State == ESkinwalkerState::AnimalForm || State == ESkinwalkerState::Dying)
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

void ASkinwalker::ScareAnimals(float Radius)
{
	for (TActorIterator<AWildAnimal> It(GetWorld()); It; ++It)
	{
		if (GetDistanceTo(*It) < Radius)
		{
			It->Scare(GetActorLocation());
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

FVector ASkinwalker::KeepOutOfCabin(const FVector& Point) const
{
	// Пока печь горит — к хижине ближе 13 м не подходит, кружит вокруг
	const ACabin* Cabin = GetCabin();
	const AHorrorGameState* Story = GetStory();
	if (!Cabin || !Story || !Story->IsFireBurning())
	{
		return Point;
	}
	const FVector C = Cabin->GetActorLocation();
	if (FVector::Dist2D(Point, C) >= 1300.f)
	{
		return Point;
	}
	FVector Dir = (Point - C).GetSafeNormal2D();
	if (Dir.IsNearlyZero())
	{
		Dir = (GetActorLocation() - C).GetSafeNormal2D();
	}
	if (Dir.IsNearlyZero())
	{
		Dir = FVector::ForwardVector;
	}
	return FVector(C.X + Dir.X * 1500.f, C.Y + Dir.Y * 1500.f, Point.Z);
}

FVector ASkinwalker::ClampToMap(const FVector& Point) const
{
	return FVector(
		FMath::Clamp(Point.X, -SkinwalkerMapHalfSize, SkinwalkerMapHalfSize),
		FMath::Clamp(Point.Y, -SkinwalkerMapHalfSize, SkinwalkerMapHalfSize),
		Point.Z);
}

// ---------------------------------------------------------------- стук в стены хижины

void ASkinwalker::TryKnock(const TArray<AHorrorCharacter*>& Players, float Now)
{
	AHorrorGameState* Story = GetStory();
	if (Now < NextKnockTime || !Story || Story->Stage != EStoryStage::Night
		|| (State != ESkinwalkerState::Stalking && State != ESkinwalkerState::AnimalForm))
	{
		return;
	}
	ACabin* Cabin = GetCabin();
	if (!Cabin || FVector::Dist2D(Cabin->GetActorLocation(), GetActorLocation()) > 4500.f)
	{
		return;
	}
	bool bSomeoneInside = false;
	for (const AHorrorCharacter* P : Players)
	{
		bSomeoneInside |= Cabin->IsInside(P->GetActorLocation());
	}
	if (!bSomeoneInside)
	{
		return;
	}
	NextKnockTime = Now + FMath::FRandRange(14.f, 28.f);
	// Стучит в стену с той стороны, где стоит
	const FVector Dir = (GetActorLocation() - Cabin->GetActorLocation()).GetSafeNormal2D();
	const FVector Point = Cabin->GetActorLocation() + Dir * 320.f + FVector(0.f, 0.f, 130.f);
	Story->MulticastSfx(ESfx::Knock, Point, false, 1.4f, 3500.f);
	UE_LOG(LogSkinwalker, Display, TEXT("Skinwalker knocks on the cabin wall"));
}

// ---------------------------------------------------------------- чужие голоса

void ASkinwalker::TryMimic(const TArray<AHorrorCharacter*>& Players, float Now)
{
	NextMimicTime = Now + 2.f; // не сложилось — попробуем чуть позже
	if (State == ESkinwalkerState::Hunting || State == ESkinwalkerState::Dragging || Players.Num() == 0)
	{
		return;
	}
	const bool bDeer = GetAnimalKind() == EAnimalKind::Deer;
	if (bDeer && (!bDeerWarned || BeamTicks > 0)) return;
	float Nearest = TNumericLimits<float>::Max();
	const AHorrorCharacter* Listener = nullptr;
	for (const AHorrorCharacter* P : Players)
	{
		if (GetDistanceTo(P) < Nearest)
		{
			Nearest = GetDistanceTo(P);
			Listener = P;
		}
	}
	// Из леса зовёт издалека, в облике — говорит рядом с группой
	const bool bDisguised = State == ESkinwalkerState::Disguised;
	if (bDisguised ? Nearest > 2500.f : (Nearest < (bDeer ? 450.f : 700.f) || Nearest > MimicRange))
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
		if (bDeer && Listener && Candidates.Num() > 1)
		{
			Candidates.Remove(Listener->GetPlayerState<AHorrorPlayerState>());
		}
		if (Candidates.Num() == 0)
		{
			if (bDeer && Now < LureUntil)
			{
				if (AHorrorGameState* Story = GetStory())
					Story->MulticastSfx(ESfx::Wail, GetActorLocation(), false, .73f, 4200.f);
			}
			NextMimicTime = Now + 5.f;
			return;
		}
		Who = Candidates[FMath::RandRange(0, Candidates.Num() - 1)];
	}
	const int32 ClipId = Who->GetRandomClipId();
	UE_LOG(LogSkinwalker, Display, TEXT("Skinwalker mimics %s (clip %d, %s)"), *Who->GetPlayerName(), ClipId,
		bDeer ? TEXT("deer") : (bDisguised ? TEXT("disguised") : TEXT("from the woods")));
	if (bDeer)
	{
		LureUntil = Now + 4.4f;
		StopMoving();
	}
	MulticastMimic(Who, ClipId);
	NextMimicTime = Now + (bDeer ? FMath::FRandRange(12.f, 16.f) :
		FMath::FRandRange(MimicInterval.X, MimicInterval.Y) * (bDisguised ? 0.6f : 1.f));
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
	const float Pitch = GetAnimalKind() == EAnimalKind::Deer ? .946f : .97f; // чуть ниже — почти незаметно, но не по себе
	USoundWave* Sound = AHorrorPlayerState::MakeSound(this, *Clip);
	USceneComponent* Mouth = DisguiseBody->IsVisible() ? DisguiseBody.Get() : (AnimalRoot->IsVisible() ? AnimalRoot.Get() : MonsterBody.Get());
	if (DisguiseBody->IsVisible() && DisguiseAnim.HeadComponent())
	{
		Mouth = DisguiseAnim.HeadComponent(); // чужой голос звучит из головы
	}
	FVector Offset(0.f, 0.f, 160.f);
	if (AnimalRoot->IsVisible() && AnimalRig.Neck)
	{
		Mouth = AnimalRig.Neck;
		Offset = FVector(51,0,43);
	}
	else if (Mouth == DisguiseAnim.HeadComponent())
	{
		Offset = FVector::ZeroVector;
	}
	UAudioComponent* Audio = UGameplayStatics::SpawnSoundAttached(Sound, Mouth, NAME_None, Offset,
		EAttachLocation::KeepRelativeOffset, true, 1.2f, Pitch, 0.f, MimicAttenuation);
	if (Audio)
	{
		++Who->HeardEchoes;
		SpeakingUntil = GetWorld()->GetTimeSeconds() + Clip->GetDuration()/Pitch;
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
