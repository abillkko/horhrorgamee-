#include "Snowfall.h"

#include "Camera/PlayerCameraManager.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInterface.h"
#include "UObject/ConstructorHelpers.h"

ASnowfall::ASnowfall()
{
	PrimaryActorTick.bCanEverTick = true;
	bReplicates = false;

	Flakes = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Flakes"));
	Flakes->SetMobility(EComponentMobility::Movable);
	Flakes->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Flakes->SetCastShadow(false);
	RootComponent = Flakes;

	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (Cube.Succeeded())
	{
		Flakes->SetStaticMesh(Cube.Object);
	}
}

void ASnowfall::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	if (FlakeMaterial && Flakes)
	{
		Flakes->SetMaterial(0, FlakeMaterial);
	}
}

void ASnowfall::BeginPlay()
{
	Super::BeginPlay();

	if (GetNetMode() == NM_DedicatedServer)
	{
		SetActorTickEnabled(false);
		return;
	}

	SetActorLocation(FVector::ZeroVector);
	if (!FlakeMaterial)
	{
		// Запасной вариант: материал, который создаёт скрипт сборки карты
		FlakeMaterial = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Environment/M_Snowflake.M_Snowflake"));
	}
	if (FlakeMaterial)
	{
		Flakes->SetMaterial(0, FlakeMaterial);
	}
	UE_LOG(LogTemp, Display, TEXT("Snowfall: FlakeMaterial=%s, slot0=%s"),
		*GetNameSafe(FlakeMaterial), *GetNameSafe(Flakes->GetMaterial(0)));
	FRandomStream Rand(42);
	Positions.SetNum(FlakeCount);
	Phases.SetNum(FlakeCount);
	Transforms.SetNum(FlakeCount);
	for (int32 i = 0; i < FlakeCount; ++i)
	{
		Positions[i] = FVector(Rand.FRandRange(-Radius, Radius), Rand.FRandRange(-Radius, Radius),
							   Rand.FRandRange(-Height * 0.5f, Height * 0.5f));
		Phases[i] = Rand.FRandRange(0.f, 2.f * PI);
		Transforms[i] = FTransform(FQuat::Identity, Positions[i], FVector(FlakeScale));
	}
	Flakes->ClearInstances();
	Flakes->AddInstances(Transforms, false, true);
}

void ASnowfall::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	const APlayerController* PC = GetWorld()->GetFirstPlayerController();
	if (!PC || !PC->PlayerCameraManager || Positions.Num() == 0)
	{
		return;
	}

	const FVector Center = PC->PlayerCameraManager->GetCameraLocation();
	const float Time = GetWorld()->GetTimeSeconds();
	auto Wrap = [](double Offset, double HalfExtent)
	{
		const double Width = 2.0 * HalfExtent;
		return Offset - Width * FMath::FloorToDouble((Offset + HalfExtent) / Width);
	};

	for (int32 i = 0; i < Positions.Num(); ++i)
	{
		const float Sway = FMath::Sin(Time * 1.7f + Phases[i]) * 40.f;
		const float Weight = 0.45f + 0.55f * (Phases[i] / (2.f * PI));
		FVector P = Positions[i] + (Wind + FVector(Sway, Sway * 0.5f, -FallSpeed * Weight)) * DeltaSeconds;

		// Держим снежинки в кубе вокруг камеры
		FVector R = P - Center;
		R.X = Wrap(R.X, Radius);
		R.Y = Wrap(R.Y, Radius);
		R.Z = Wrap(R.Z, Height * 0.5f);
		P = Center + R;

		Positions[i] = P;
		Transforms[i].SetLocation(P);
		const float Fade = FMath::SmoothStep(NearClip, NearClip + 190.f, static_cast<float>(R.Size()));
		Transforms[i].SetScale3D(FVector(FlakeScale * Weight * Fade));
	}

	Flakes->BatchUpdateInstancesTransforms(0, Transforms, true, true, true);
}
