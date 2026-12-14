#include "HorrorCar.h"

#include "HorrorCharacter.h"
#include "Components/BoxComponent.h"
#include "Components/SpotLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Net/UnrealNetwork.h"

DEFINE_LOG_CATEGORY_STATIC(LogHorrorCar, Log, All);

namespace
{
	// Габариты модели SM_Car: 4.4 x 1.8 м, колёса на ±1.4 м по длине и ±0.85 м по ширине
	constexpr float WheelBase = 140.f;
	constexpr float WheelTrack = 80.f;

	float Approach(float Value, float Target, float Step)
	{
		return Value < Target ? FMath::Min(Value + Step, Target) : FMath::Max(Value - Step, Target);
	}
}

AHorrorCar::AHorrorCar()
{
	PrimaryActorTick.bCanEverTick = true;
	bReplicates = true;
	SetReplicatingMovement(false); // своё положение рассылаем сами (FCarMoveState)
	bAlwaysRelevant = true;
	SetNetUpdateFrequency(30.f);

	USceneComponent* Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	Root->SetMobility(EComponentMobility::Movable);
	RootComponent = Root;

	Mesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Mesh"));
	Mesh->SetupAttachment(Root);
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Mesh->SetCanEverAffectNavigation(false);
	CarMesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(TEXT("/Game/Environment/Meshes/SM_Car.SM_Car")));

	// Корпус: в него упираются игроки и скинволкер
	Box = CreateDefaultSubobject<UBoxComponent>(TEXT("Box"));
	Box->SetupAttachment(Root);
	Box->SetRelativeLocation(FVector(-5.f, 0.f, 88.f));
	Box->InitBoxExtent(FVector(222.f, 92.f, 78.f));
	Box->SetCollisionProfileName(TEXT("BlockAllDynamic"));
	Box->SetCanEverAffectNavigation(false);

	auto MakeHeadlight = [this, Root](const TCHAR* Name, float Side)
	{
		USpotLightComponent* Light = CreateDefaultSubobject<USpotLightComponent>(Name);
		Light->SetupAttachment(Root);
		Light->SetRelativeLocation(FVector(235.f, Side * 60.f, 85.f));
		Light->SetRelativeRotation(FRotator(-6.f, 0.f, 0.f));
		Light->IntensityUnits = ELightUnits::Candelas;
		Light->Intensity = 600.f;
		Light->AttenuationRadius = 4500.f;
		Light->InnerConeAngle = 14.f;
		Light->OuterConeAngle = 32.f;
		Light->LightColor = FColor(255, 235, 191);
		return Light;
	};
	HeadlightLeft = MakeHeadlight(TEXT("HeadlightLeft"), -1.f);
	HeadlightRight = MakeHeadlight(TEXT("HeadlightRight"), 1.f);

	Occupants.SetNum(NumSeats);
}

void AHorrorCar::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AHorrorCar, Move);
	DOREPLIFETIME(AHorrorCar, Occupants);
	DOREPLIFETIME(AHorrorCar, bEngineDead);
}

void AHorrorCar::KillEngine()
{
	bEngineDead = true;
	OnRep_EngineDead();
}

void AHorrorCar::OnRep_EngineDead()
{
	// Фары гаснут вместе с мотором
	HeadlightLeft->SetVisibility(!bEngineDead);
	HeadlightRight->SetVisibility(!bEngineDead);
}

void AHorrorCar::BeginPlay()
{
	Super::BeginPlay();
	if (UStaticMesh* Loaded = CarMesh.LoadSynchronous())
	{
		Mesh->SetStaticMesh(Loaded);
	}
	Occupants.SetNum(NumSeats);

	// Земля и дорога: по ним едем, а не врезаемся в них
	for (TActorIterator<AActor> It(GetWorld()); It; ++It)
	{
		TArray<UStaticMeshComponent*> Comps;
		It->GetComponents(Comps);
		for (const UStaticMeshComponent* Comp : Comps)
		{
			const FString Name = Comp->GetStaticMesh() ? Comp->GetStaticMesh()->GetName() : FString();
			if (Name.Contains(TEXT("Terrain")) || Name.Contains(TEXT("Road")))
			{
				GroundActors.Add(*It);
				break;
			}
		}
	}

	Yaw = GetActorRotation().Yaw;
	if (HasAuthority())
	{
		FVector Loc;
		FRotator Rot;
		if (FitToGround(GetActorLocation(), Yaw, Loc, Rot))
		{
			SetActorLocationAndRotation(Loc, Rot);
		}
		Move = MakeState();
	}
}

FVector AHorrorCar::GetSeatOffset(int32 Seat)
{
	// Водитель слева спереди. Высота — центр капсулы сидящего (глаза на ~1.35 м).
	const float X = Seat < 2 ? -5.f : -95.f;
	const float Y = Seat % 2 == 0 ? -40.f : 40.f;
	return FVector(X, Y, 71.f);
}

AHorrorCharacter* AHorrorCar::GetDriver() const
{
	return Occupants.Num() > 0 && IsValid(Occupants[0]) ? Occupants[0].Get() : nullptr;
}

int32 AHorrorCar::GetSeatOf(const AHorrorCharacter* Who) const
{
	for (int32 i = 0; i < Occupants.Num(); ++i)
	{
		if (Who && Occupants[i] == Who)
		{
			return i;
		}
	}
	return INDEX_NONE;
}

bool AHorrorCar::HasFreeSeat() const
{
	for (const TObjectPtr<AHorrorCharacter>& O : Occupants)
	{
		if (!IsValid(O))
		{
			return true;
		}
	}
	return false;
}

int32 AHorrorCar::Enter(AHorrorCharacter* Who, bool bPreferDriver)
{
	if (!HasAuthority() || !Who || GetSeatOf(Who) != INDEX_NONE)
	{
		return INDEX_NONE;
	}
	int32 Best = INDEX_NONE;
	float BestDist = TNumericLimits<float>::Max();
	for (int32 i = 0; i < Occupants.Num(); ++i)
	{
		if (IsValid(Occupants[i]))
		{
			continue;
		}
		if (bPreferDriver && i == 0)
		{
			Best = 0;
			break;
		}
		const float Dist = FVector::Dist(Who->GetActorLocation(), GetActorTransform().TransformPosition(GetSeatOffset(i)));
		if (Dist < BestDist)
		{
			BestDist = Dist;
			Best = i;
		}
	}
	if (Best == INDEX_NONE)
	{
		return INDEX_NONE;
	}
	Occupants[Best] = Who;
	Who->SitInCar(this, Best);
	UE_LOG(LogHorrorCar, Display, TEXT("%s sat in seat %d"), *GetNameSafe(Who), Best);
	return Best;
}

void AHorrorCar::Exit(AHorrorCharacter* Who)
{
	const int32 Seat = GetSeatOf(Who);
	if (!HasAuthority() || Seat == INDEX_NONE)
	{
		return;
	}
	Occupants[Seat] = nullptr;

	// Выходим со своей стороны; занято — с другой, сзади или спереди
	const float Side = GetSeatOffset(Seat).Y > 0.f ? 1.f : -1.f;
	const FVector Offsets[] = {
		FVector(GetSeatOffset(Seat).X, Side * 175.f, 0.f), FVector(GetSeatOffset(Seat).X, -Side * 175.f, 0.f),
		FVector(-340.f, 0.f, 0.f), FVector(340.f, 0.f, 0.f) };
	FVector Spot = GetActorLocation() + FVector(0.f, 0.f, 300.f);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(CarExit), false, Who);
	for (const FVector& Offset : Offsets)
	{
		FVector Candidate = GetActorTransform().TransformPosition(Offset);
		float GroundZ = 0.f;
		if (!GroundHeight(Candidate, GroundZ))
		{
			continue;
		}
		Candidate.Z = GroundZ + 95.f;
		if (!GetWorld()->OverlapBlockingTestByChannel(Candidate, FQuat::Identity, ECC_Pawn,
				FCollisionShape::MakeCapsule(40.f, 88.f), Params))
		{
			Spot = Candidate;
			break;
		}
	}
	Who->LeaveCar(Spot);
	UE_LOG(LogHorrorCar, Display, TEXT("%s left seat %d"), *GetNameSafe(Who), Seat);
}

bool AHorrorCar::IsLocallySimulated() const
{
	const AHorrorCharacter* Driver = GetDriver();
	return IsValid(Driver) ? Driver->IsLocallyControlled() : HasAuthority();
}

FCarMoveState AHorrorCar::MakeState() const
{
	FCarMoveState State;
	State.Location = GetActorLocation();
	State.Rotation = GetActorRotation();
	State.Speed = Speed;
	return State;
}

void AHorrorCar::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (IsLocallySimulated())
	{
		if (bHasRemoteTarget)
		{
			// Только что сели за руль — продолжаем с того, что видели
			bHasRemoteTarget = false;
			Yaw = GetActorRotation().Yaw;
			Speed = Move.Speed;
		}
		Simulate(DeltaSeconds);
		if (HasAuthority())
		{
			Move = MakeState();
		}
		else if (AHorrorCharacter* Driver = GetDriver())
		{
			SendTimer -= DeltaSeconds;
			if (SendTimer <= 0.f)
			{
				SendTimer = 1.f / 30.f;
				Driver->SendCarMove(this, GetActorLocation(), GetActorRotation(), Speed);
			}
		}
	}
	else if (!HasAuthority() && bHasRemoteTarget)
	{
		// Чужая машина: плавно догоняем то, что прислал сервер
		const FVector Loc = FMath::VInterpTo(GetActorLocation(), Move.Location, DeltaSeconds, 12.f);
		const FRotator Rot = FMath::RInterpTo(GetActorRotation(), Move.Rotation, DeltaSeconds, 12.f);
		SetActorLocationAndRotation(Loc, Rot);
		Speed = Move.Speed;
	}
}

void AHorrorCar::OnRep_Move()
{
	if (IsLocallySimulated())
	{
		return; // за рулём мы сами
	}
	bHasRemoteTarget = true;
	if (FVector::DistSquared(GetActorLocation(), Move.Location) > FMath::Square(1500.f))
	{
		SetActorLocationAndRotation(Move.Location, Move.Rotation);
	}
}

void AHorrorCar::ApplyDriverMove(const FVector& NewLocation, const FRotator& NewRotation, float NewSpeed)
{
	if (!HasAuthority())
	{
		return;
	}
	// Защита от чудес: машина не телепортируется дальше, чем может проехать
	if (FVector::DistSquared(GetActorLocation(), NewLocation) > FMath::Square(1200.f))
	{
		return;
	}
	SetActorLocationAndRotation(NewLocation, NewRotation);
	Speed = NewSpeed;
	Yaw = NewRotation.Yaw;
	Move = MakeState();
	LogMovement(TEXT("remote driver"));
}

void AHorrorCar::LogMovement(const TCHAR* Who)
{
	// Для автотестов: где машина (раз в 2 с)
	static const bool bLog = FParse::Param(FCommandLine::Get(), TEXT("AutoShot"));
	const float Now = GetWorld()->GetTimeSeconds();
	if (bLog && Now >= NextLogTime && FMath::Abs(Speed) > 1.f)
	{
		NextLogTime = Now + 2.f;
		UE_LOG(LogHorrorCar, Display, TEXT("Car (%s) at %s speed %.0f"), Who, *GetActorLocation().ToCompactString(), Speed);
	}
}

bool AHorrorCar::GroundHeight(const FVector& Point, float& OutZ) const
{
	FCollisionQueryParams Params(SCENE_QUERY_STAT(CarGround), true, this);
	for (const TObjectPtr<AHorrorCharacter>& O : Occupants)
	{
		Params.AddIgnoredActor(O);
	}
	TArray<FHitResult> Hits;
	GetWorld()->LineTraceMultiByChannel(Hits, Point + FVector(0.f, 0.f, 400.f), Point - FVector(0.f, 0.f, 900.f),
		ECC_WorldStatic, Params);
	for (const FHitResult& Hit : Hits)
	{
		if (GroundActors.Num() == 0 || GroundActors.Contains(Hit.GetActor()))
		{
			OutZ = Hit.ImpactPoint.Z;
			return true;
		}
	}
	return false;
}

bool AHorrorCar::FitToGround(const FVector& XY, float InYaw, FVector& OutLocation, FRotator& OutRotation) const
{
	const FRotator YawRot(0.f, InYaw, 0.f);
	const FVector Forward = YawRot.Vector();
	const FVector Right = FRotationMatrix(YawRot).GetUnitAxis(EAxis::Y);
	float FL, FR, RL, RR;
	if (!GroundHeight(XY + Forward * WheelBase - Right * WheelTrack, FL) ||
		!GroundHeight(XY + Forward * WheelBase + Right * WheelTrack, FR) ||
		!GroundHeight(XY - Forward * WheelBase - Right * WheelTrack, RL) ||
		!GroundHeight(XY - Forward * WheelBase + Right * WheelTrack, RR))
	{
		return false;
	}
	const float Front = (FL + FR) * 0.5f;
	const float Rear = (RL + RR) * 0.5f;
	const float Left = (FL + RL) * 0.5f;
	const float RightZ = (FR + RR) * 0.5f;
	const float Pitch = FMath::RadiansToDegrees(FMath::Atan2(Front - Rear, WheelBase * 2.f));
	const float Roll = FMath::RadiansToDegrees(FMath::Atan2(Left - RightZ, WheelTrack * 2.f));
	OutLocation = FVector(XY.X, XY.Y, (Front + Rear) * 0.5f + 2.f);
	OutRotation = FRotator(Pitch, InYaw, Roll);
	return true;
}

void AHorrorCar::Simulate(float DeltaSeconds)
{
	const bool bHasDriver = GetDriver() != nullptr;
	// Бензин кончился — газ не работает, только руль и накат
	const float Throttle = bHasDriver && !bEngineDead ? FMath::Clamp(DriverInput.Y, -1.f, 1.f) : 0.f;
	const float Steer = bHasDriver ? FMath::Clamp(DriverInput.X, -1.f, 1.f) : 0.f;

	// Газ, тормоз, задний ход, накат
	if (Throttle > 0.05f)
	{
		Speed = Speed < 0.f ? Approach(Speed, 0.f, BrakeDeceleration * DeltaSeconds)
			: Approach(Speed, MaxSpeed * Throttle, Acceleration * DeltaSeconds);
	}
	else if (Throttle < -0.05f)
	{
		Speed = Speed > 0.f ? Approach(Speed, 0.f, BrakeDeceleration * DeltaSeconds)
			: Approach(Speed, -MaxReverseSpeed * -Throttle, Acceleration * 0.7f * DeltaSeconds);
	}
	else
	{
		Speed = Approach(Speed, 0.f, RollingDeceleration * DeltaSeconds);
	}
	if (FMath::Abs(Speed) < 1.f)
	{
		Speed = 0.f;
		return;
	}

	// Руль работает только на ходу, задом — в обратную сторону
	const float SpeedFactor = FMath::Clamp(Speed / 500.f, -1.f, 1.f);
	const float NewYaw = Yaw + Steer * TurnRate * SpeedFactor * DeltaSeconds;
	const FVector From = GetActorLocation();
	const FVector Dir = FRotator(0.f, NewYaw, 0.f).Vector() * FMath::Sign(Speed);
	const FVector To2D = From + FRotator(0.f, NewYaw, 0.f).Vector() * Speed * DeltaSeconds;

	// Препятствия: корпус приподнят над землёй, саму землю и дорогу не считаем
	FCollisionQueryParams Params(SCENE_QUERY_STAT(CarSweep), false, this);
	for (const TObjectPtr<AActor>& Ground : GroundActors)
	{
		Params.AddIgnoredActor(Ground);
	}
	for (const TObjectPtr<AHorrorCharacter>& O : Occupants)
	{
		Params.AddIgnoredActor(O);
	}
	const FVector Lift(0.f, 0.f, 100.f);
	const FCollisionShape Shape = FCollisionShape::MakeBox(FVector(215.f, 86.f, 45.f));
	TArray<FHitResult> Hits;
	GetWorld()->SweepMultiByChannel(Hits, From + Lift, To2D + Lift, FRotator(0.f, NewYaw, 0.f).Quaternion(),
		ECC_Vehicle, Shape, Params);
	for (const FHitResult& Hit : Hits)
	{
		// Уже стоим вплотную, но отъезжаем от препятствия — пропускаем
		if (Hit.bStartPenetrating && FVector::DotProduct(Hit.Normal, Dir) > 0.f)
		{
			continue;
		}
		if (Hit.bBlockingHit)
		{
			UE_LOG(LogHorrorCar, Verbose, TEXT("Car hit %s"), *GetNameSafe(Hit.GetActor()));
			Speed = -Speed * 0.15f;
			return;
		}
	}

	FVector NewLocation;
	FRotator NewRotation;
	if (!FitToGround(To2D, NewYaw, NewLocation, NewRotation)
		|| FMath::Abs(NewRotation.Pitch) > 30.f || FMath::Abs(NewRotation.Roll) > 32.f
		|| NewLocation.Z - From.Z > 60.f)
	{
		Speed = 0.f; // слишком круто или обрыв
		return;
	}

	// Немного «подвески»: наклоны догоняют землю плавно
	FRotator Smoothed = FMath::RInterpTo(GetActorRotation(), NewRotation, DeltaSeconds, 10.f);
	Smoothed.Yaw = NewYaw;
	Yaw = NewYaw;
	SetActorLocationAndRotation(NewLocation, Smoothed);
	LogMovement(HasAuthority() ? TEXT("server") : TEXT("client driver"));
}
