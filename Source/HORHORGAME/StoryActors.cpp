#include "StoryActors.h"

#include "HorrorArt.h"
#include "HorrorCharacter.h"
#include "HorrorGameState.h"
#include "InstancedProps.h"
#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerState.h"
#include "Net/UnrealNetwork.h"

namespace
{
	const FLinearColor Iron(0.035f, 0.033f, 0.032f);
	const FLinearColor Wood(0.62f, 0.48f, 0.34f);
	const FLinearColor DarkWood(0.3f, 0.22f, 0.15f);
	const FLinearColor FireColor(1.f, 0.45f, 0.12f);
	const FLinearColor BoneColor(0.82f, 0.78f, 0.68f);

	UPointLightComponent* MakeLight(AActor* Owner, USceneComponent* Root, const TCHAR* Name)
	{
		UPointLightComponent* Light = Owner->CreateDefaultSubobject<UPointLightComponent>(Name);
		Light->SetupAttachment(Root);
		Light->IntensityUnits = ELightUnits::Candelas;
		Light->Intensity = 0.f;
		Light->SetCastShadows(false);
		Light->SetVisibility(false);
		return Light;
	}

	void ClearTrees(UWorld* World, const FVector& Center, float Radius)
	{
		for (TActorIterator<AInstancedProps> It(World); It; ++It)
		{
			It->RemoveInstancesNear(Center, Radius);
		}
	}

	float Flicker(float Time, float Seed)
	{
		return 0.82f + 0.12f * FMath::PerlinNoise1D(Time * 3.1f + Seed) + 0.06f * FMath::Sin(Time * 17.f + Seed);
	}
}

// ================================================================ AStoryInteractable

AStoryInteractable::AStoryInteractable()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickInterval = 0.05f;
	bReplicates = true;
	bAlwaysRelevant = true;
	SetReplicatingMovement(false);

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent = Root;
	Light = MakeLight(this, Root, TEXT("Light"));
}

void AStoryInteractable::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AStoryInteractable, Kind);
	DOREPLIFETIME(AStoryInteractable, Index);
	DOREPLIFETIME(AStoryInteractable, bUsed);
}

void AStoryInteractable::BeginPlay()
{
	Super::BeginPlay();
	BuildVisual();
	OnRep_Used();
}

AHorrorGameState* AStoryInteractable::GetStory() const
{
	return GetWorld() ? GetWorld()->GetGameState<AHorrorGameState>() : nullptr;
}

void AStoryInteractable::BuildVisual()
{
	using namespace HorrorArt;
	TArray<TObjectPtr<USceneComponent>>* P = &Parts;

	switch (Kind)
	{
	case EInteractKind::Note:
	{
		// Колышек с запиской и свечой в банке — чтобы ночью её было видно издалека
		AddPart(this, Root, EArtShape::Cylinder, FVector(0.f, 0.f, 55.f), FVector(7.f, 7.f, 110.f), FRotator::ZeroRotator, DarkWood, EArtMat::Bark, false, P);
		AddPart(this, Root, EArtShape::Cube, FVector(4.5f, 0.f, 92.f), FVector(1.f, 18.f, 24.f), FRotator(0.f, 0.f, 4.f), FLinearColor(0.9f, 0.87f, 0.78f), EArtMat::Plain, false, P);
		AddPart(this, Root, EArtShape::Cylinder, FVector(0.f, 0.f, 116.f), FVector(10.f, 10.f, 12.f), FRotator::ZeroRotator, FLinearColor(0.4f, 0.5f, 0.45f), EArtMat::Plain, false, P);
		FirePart = AddPart(this, Root, EArtShape::Sphere, FVector(0.f, 0.f, 117.f), FVector(4.f, 4.f, 6.f), FRotator::ZeroRotator, FireColor * 3.f, EArtMat::Glow, false, P);
		Light->SetRelativeLocation(FVector(0.f, 0.f, 125.f));
		Light->AttenuationRadius = 650.f;
		LightBase = 18.f;
		Light->LightColor = FColor(255, 170, 90);
		Light->SetVisibility(true);
		break;
	}
	case EInteractKind::Stove:
	{
		if (UStaticMesh* Mesh = FindUserMesh(TEXT("SM_Stove")))
		{
			AddMesh(this, Root, Mesh, FVector::ZeroVector, FRotator::ZeroRotator, true, P);
		}
		else
		{
			AddPart(this, Root, EArtShape::Cube, FVector(0.f, 0.f, 45.f), FVector(90.f, 80.f, 90.f), FRotator::ZeroRotator, Iron, EArtMat::Plain, true, P);
			AddPart(this, Root, EArtShape::Cube, FVector(0.f, 0.f, 93.f), FVector(100.f, 90.f, 6.f), FRotator::ZeroRotator, Iron * 1.5f, EArtMat::Plain, false, P);
			AddPart(this, Root, EArtShape::Cylinder, FVector(-15.f, 0.f, 190.f), FVector(22.f, 22.f, 190.f), FRotator::ZeroRotator, Iron, EArtMat::Plain, false, P);
			for (const float Y : { -30.f, 30.f })
			{
				AddPart(this, Root, EArtShape::Cube, FVector(30.f, Y, 4.f), FVector(10.f, 10.f, 8.f), FRotator::ZeroRotator, Iron, EArtMat::Plain, false, P);
			}
		}
		// Топка: светится, когда горит
		FirePart = AddPart(this, Root, EArtShape::Cube, FVector(46.f, 0.f, 40.f), FVector(4.f, 44.f, 32.f), FRotator::ZeroRotator, FireColor * 3.f, EArtMat::Glow, false, P);
		Light->SetRelativeLocation(FVector(75.f, 0.f, 25.f));
		Light->AttenuationRadius = 1000.f;
		Light->LightColor = FColor(255, 140, 60);
		LightBase = 30.f;
		break;
	}
	case EInteractKind::Journal:
	{
		AddPart(this, Root, EArtShape::Cube, FVector(0.f, 0.f, 2.5f), FVector(26.f, 19.f, 5.f), FRotator(0.f, 12.f, 0.f), FLinearColor(0.35f, 0.12f, 0.08f), EArtMat::Plain, false, P);
		AddPart(this, Root, EArtShape::Cube, FVector(0.f, 0.f, 5.2f), FVector(24.f, 17.f, 0.6f), FRotator(0.f, 12.f, 0.f), FLinearColor(0.9f, 0.86f, 0.75f), EArtMat::Plain, false, P);
		AddPart(this, Root, EArtShape::Cylinder, FVector(-8.f, -26.f, 8.f), FVector(6.f, 6.f, 16.f), FRotator::ZeroRotator, FLinearColor(0.85f, 0.82f, 0.7f), EArtMat::Plain, false, P);
		FirePart = AddPart(this, Root, EArtShape::Sphere, FVector(-8.f, -26.f, 19.f), FVector(3.f, 3.f, 5.f), FRotator::ZeroRotator, FireColor * 3.f, EArtMat::Glow, false, P);
		Light->SetRelativeLocation(FVector(-8.f, -26.f, 30.f));
		Light->AttenuationRadius = 450.f;
		Light->LightColor = FColor(255, 180, 100);
		LightBase = 10.f;
		Light->SetVisibility(true);
		break;
	}
	case EInteractKind::Woodpile:
	{
		if (UStaticMesh* Mesh = FindUserMesh(TEXT("SM_Woodpile")))
		{
			AddMesh(this, Root, Mesh, FVector::ZeroVector, FRotator::ZeroRotator, true, P);
			break;
		}
		// Поленья штабелем под навесом
		for (int32 Row = 0; Row < 3; ++Row)
		{
			for (int32 Col = 0; Col < 4 - Row; ++Col)
			{
				const float Y = (Col - (3 - Row) * 0.5f) * 24.f;
				AddPart(this, Root, EArtShape::Cylinder, FVector(0.f, Y, 12.f + Row * 21.f), FVector(22.f, 22.f, 110.f),
					FRotator(90.f, 0.f, 0.f), Wood * (0.8f + 0.1f * ((Row + Col) % 3)), EArtMat::Bark, false, P);
			}
		}
		AddPart(this, Root, EArtShape::Cube, FVector(0.f, 0.f, 55.f), FVector(120.f, 110.f, 90.f), FRotator::ZeroRotator, Wood, EArtMat::Plain, true, P)
			->SetVisibility(false); // невидимый блок — в поленницу не войти
		for (const float Y : { -60.f, 60.f })
		{
			AddPart(this, Root, EArtShape::Cube, FVector(-50.f, Y, 70.f), FVector(8.f, 8.f, 140.f), FRotator::ZeroRotator, DarkWood, EArtMat::Planks, false, P);
		}
		AddPart(this, Root, EArtShape::Cube, FVector(-10.f, 0.f, 145.f), FVector(140.f, 150.f, 6.f), FRotator(-12.f, 0.f, 0.f), DarkWood, EArtMat::Roof, false, P);
		break;
	}
	case EInteractKind::Ammo:
	{
		// Деревянный ящик охотника, на нём картонная пачка патронов и химсвет — видно в темноте
		AddPart(this, Root, EArtShape::Cube, FVector(0.f, 0.f, 14.f), FVector(46.f, 30.f, 28.f), FRotator::ZeroRotator, FLinearColor(0.42f, 0.3f, 0.18f), EArtMat::Planks, true, P);
		AddPart(this, Root, EArtShape::Cube, FVector(0.f, 0.f, 28.5f), FVector(48.f, 32.f, 2.f), FRotator::ZeroRotator, FLinearColor(0.32f, 0.22f, 0.13f), EArtMat::Planks, false, P);
		AddPart(this, Root, EArtShape::Cube, FVector(4.f, -3.f, 33.f), FVector(16.f, 9.f, 7.f), FRotator(0.f, 14.f, 0.f), FLinearColor(0.75f, 0.16f, 0.1f), EArtMat::Plain, false, P);
		AddPart(this, Root, EArtShape::Cube, FVector(4.f, -3.f, 36.6f), FVector(14.f, 7.f, 0.4f), FRotator(0.f, 14.f, 0.f), FLinearColor(0.9f, 0.85f, 0.7f), EArtMat::Plain, false, P);
		FirePart = AddPart(this, Root, EArtShape::Cylinder, FVector(-14.f, 8.f, 33.f), FVector(2.5f, 2.5f, 12.f), FRotator(0.f, 0.f, 70.f), FLinearColor(0.4f, 1.f, 0.3f) * 3.f, EArtMat::Glow, false, P);
		Light->SetRelativeLocation(FVector(-14.f, 8.f, 45.f));
		Light->AttenuationRadius = 500.f;
		Light->LightColor = FColor(120, 255, 100);
		LightBase = 6.f;
		Light->SetIntensity(LightBase);
		Light->SetVisibility(true);
		break;
	}
	case EInteractKind::Hide:
	{
		// Рама из жердей, на ней — старая шкура с рогатым черепом
		for (const float Y : { -80.f, 80.f })
		{
			AddPart(this, Root, EArtShape::Cylinder, FVector(0.f, Y, 100.f), FVector(9.f, 9.f, 200.f), FRotator(0.f, 0.f, Y > 0.f ? -6.f : 6.f), DarkWood, EArtMat::Bark, false, P);
		}
		AddPart(this, Root, EArtShape::Cylinder, FVector(0.f, 0.f, 190.f), FVector(8.f, 8.f, 190.f), FRotator(0.f, 0.f, 90.f), DarkWood, EArtMat::Bark, false, P);
		if (UStaticMesh* Mesh = FindUserMesh(TEXT("SM_Hide")))
		{
			HidePart = AddMesh(this, Root, Mesh, FVector(0.f, 0.f, 0.f), FRotator::ZeroRotator, false, P);
		}
		else
		{
			HidePart = AddPart(this, Root, EArtShape::Cube, FVector(4.f, 0.f, 115.f), FVector(5.f, 120.f, 150.f), FRotator::ZeroRotator, FLinearColor(0.35f, 0.26f, 0.2f), EArtMat::Skin, false, P);
		}
		AddPart(this, Root, EArtShape::Cube, FVector(6.f, 0.f, 200.f), FVector(26.f, 20.f, 22.f), FRotator::ZeroRotator, BoneColor, EArtMat::Bone, false, P);
		AddPart(this, Root, EArtShape::Cube, FVector(20.f, 0.f, 194.f), FVector(20.f, 12.f, 10.f), FRotator::ZeroRotator, BoneColor, EArtMat::Bone, false, P);
		for (const float Y : { -1.f, 1.f })
		{
			AddPart(this, Root, EArtShape::Cone, FVector(0.f, Y * 14.f, 225.f), FVector(6.f, 6.f, 40.f), FRotator(0.f, 0.f, Y * -30.f), BoneColor, EArtMat::Bone, false, P);
		}
		FirePart = AddPart(this, Root, EArtShape::Cone, FVector(8.f, 0.f, 90.f), FVector(110.f, 40.f, 170.f), FRotator::ZeroRotator, FireColor * 4.f, EArtMat::Glow, false, P);
		FirePart->SetVisibility(false);
		Light->SetRelativeLocation(FVector(80.f, 0.f, 140.f));
		Light->AttenuationRadius = 1600.f;
		Light->LightColor = FColor(255, 120, 50);
		LightBase = 120.f;
		break;
	}
	}
}

void AStoryInteractable::SetUsed()
{
	bUsed = true;
	OnRep_Used();
}

void AStoryInteractable::OnRep_Used()
{
	if (Kind == EInteractKind::Note && bUsed)
	{
		SetActorHiddenInGame(true);
	}
	if (Kind == EInteractKind::Hide && bUsed && HidePart)
	{
		HidePart->SetVisibility(false);
	}
}

void AStoryInteractable::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	const AHorrorGameState* Story = GetStory();
	const float Time = GetWorld()->GetTimeSeconds();
	bool bLit = LightBase > 0.f;
	switch (Kind)
	{
	case EInteractKind::Stove:
		bLit = Story && Story->IsFireBurning();
		if (Story && bLit)
		{
			// Догорает — свет слабеет
			const float Strength = FMath::Clamp(Story->FireFuel / 25.f, 0.25f, 1.f);
			Light->SetIntensity(LightBase * Strength * Flicker(Time, 1.3f));
		}
		break;
	case EInteractKind::Hide:
		bLit = Story && (Story->bBurning || bUsed) && Time < 1.e9f;
		if (bLit)
		{
			Light->SetIntensity(LightBase * Flicker(Time, 4.2f) * (bUsed ? 0.6f : 1.f));
			if (FirePart)
			{
				const float S = 0.6f + 0.4f * (Story ? FMath::Max(Story->BurnProgress, bUsed ? 1.f : 0.f) : 1.f);
				FirePart->SetRelativeScale3D(FVector(1.1f, 0.4f, 1.7f * S * (0.9f + 0.1f * FMath::Sin(Time * 21.f))));
			}
		}
		break;
	case EInteractKind::Note:
	case EInteractKind::Journal:
		Light->SetIntensity(LightBase * Flicker(Time, Index * 2.7f));
		break;
	default:
		break;
	}
	Light->SetVisibility(bLit && !IsHidden());
	if (FirePart && Kind != EInteractKind::Note && Kind != EInteractKind::Journal)
	{
		FirePart->SetVisibility(bLit);
	}
}

FString AStoryInteractable::GetHint(const AHorrorCharacter* Who) const
{
	const AHorrorGameState* Story = GetStory();
	if (!Who || !Story || bUsed)
	{
		return FString();
	}
	switch (Kind)
	{
	case EInteractKind::Note:
		return TEXT("Подобрать записку");
	case EInteractKind::Journal:
		return TEXT("Читать дневник деда");
	case EInteractKind::Woodpile:
		if (Story->Stage < EStoryStage::Cabin) return FString();
		if (Who->IsCarryingLog()) return TEXT("Отнеси полено в печь");
		return Who->HasTorch() ? FString() : TEXT("Взять полено");
	case EInteractKind::Stove:
		if (!Story->bStoveLit) return TEXT("Растопить печь");
		if (Who->IsCarryingLog()) return Story->IsFireBurning() ? TEXT("Подбросить дров") : TEXT("Разжечь огонь снова");
		if (Story->Stage == EStoryStage::Lair && !Story->TorchHolder && Story->IsFireBurning()) return TEXT("Взять факел из печи");
		if (Story->Stage == EStoryStage::Lair && !Story->TorchHolder) return TEXT("Огонь погас — нужно полено");
		return FString();
	case EInteractKind::Ammo:
		return Who->HasRifle() ? TEXT("Взять патроны (+5)") : FString();
	case EInteractKind::Hide:
		if (Story->Stage != EStoryStage::Lair) return TEXT("Старая шкура. От неё веет холодом");
		return Who->HasTorch() ? TEXT("Сжечь шкуру (держи)") : TEXT("Нужен огонь — факел из печи в хижине");
	}
	return FString();
}

bool AStoryInteractable::CanUse(const AHorrorCharacter* Who) const
{
	const AHorrorGameState* Story = GetStory();
	if (!Who || !Story || bUsed)
	{
		return false;
	}
	switch (Kind)
	{
	case EInteractKind::Hide:
		return Story->Stage == EStoryStage::Lair && Who->HasTorch();
	case EInteractKind::Ammo:
		return Who->HasRifle() && Who->GetReserveAmmo() < 35;
	case EInteractKind::Woodpile:
		return Story->Stage >= EStoryStage::Cabin && !Who->IsCarryingLog() && !Who->HasTorch();
	case EInteractKind::Stove:
		return !Story->bStoveLit || Who->IsCarryingLog()
			|| (Story->Stage == EStoryStage::Lair && !Story->TorchHolder && Story->IsFireBurning());
	default:
		return true;
	}
}

// ================================================================ AStoryProp

AStoryProp::AStoryProp()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickInterval = 0.05f;
	bReplicates = true;
	bAlwaysRelevant = true;
	SetReplicatingMovement(false);

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent = Root;
	Light = MakeLight(this, Root, TEXT("Light"));
}

void AStoryProp::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AStoryProp, Kind);
}

void AStoryProp::BeginPlay()
{
	Super::BeginPlay();
	using namespace HorrorArt;
	TArray<TObjectPtr<USceneComponent>>* P = &Parts;
	Seed = FMath::Fmod(GetActorLocation().X * 0.013f + GetActorLocation().Y * 0.007f, 100.f);

	switch (Kind)
	{
	case EPropKind::Lantern:
		ClearTrees(GetWorld(), GetActorLocation(), 300.f); // чтобы фонарь было видно издалека
		// Столб с керосиновым фонарём
		AddPart(this, Root, EArtShape::Cylinder, FVector(0.f, 0.f, 90.f), FVector(10.f, 10.f, 180.f), FRotator::ZeroRotator, DarkWood, EArtMat::Bark, false, P);
		AddPart(this, Root, EArtShape::Cube, FVector(15.f, 0.f, 175.f), FVector(36.f, 6.f, 6.f), FRotator::ZeroRotator, DarkWood, EArtMat::Plain, false, P);
		AddPart(this, Root, EArtShape::Cube, FVector(30.f, 0.f, 155.f), FVector(14.f, 14.f, 20.f), FRotator::ZeroRotator, Iron, EArtMat::Plain, false, P);
		AddPart(this, Root, EArtShape::Sphere, FVector(30.f, 0.f, 155.f), FVector(9.f, 9.f, 13.f), FRotator::ZeroRotator, FLinearColor(1.f, 0.6f, 0.25f) * 3.f, EArtMat::Glow, false, P);
		Light->SetRelativeLocation(FVector(30.f, 0.f, 150.f));
		Light->AttenuationRadius = 1100.f;
		Light->LightColor = FColor(255, 170, 90);
		LightBase = 30.f;
		break;

	case EPropKind::BoneTotem:
		ClearTrees(GetWorld(), GetActorLocation(), 250.f);
		// Шест с черепом и костями — тропа к логову
		AddPart(this, Root, EArtShape::Cylinder, FVector(0.f, 0.f, 100.f), FVector(8.f, 8.f, 200.f), FRotator(0.f, 0.f, 4.f), DarkWood, EArtMat::Bark, false, P);
		AddPart(this, Root, EArtShape::Cube, FVector(4.f, 0.f, 205.f), FVector(22.f, 16.f, 18.f), FRotator(-10.f, 0.f, 0.f), BoneColor, EArtMat::Bone, false, P);
		AddPart(this, Root, EArtShape::Cube, FVector(16.f, 0.f, 200.f), FVector(16.f, 10.f, 9.f), FRotator(-10.f, 0.f, 0.f), BoneColor, EArtMat::Bone, false, P);
		for (const float Y : { -1.f, 1.f })
		{
			AddPart(this, Root, EArtShape::Cylinder, FVector(-2.f, Y * 14.f, 228.f), FVector(4.f, 4.f, 40.f), FRotator(-20.f, 0.f, Y * -35.f), BoneColor, EArtMat::Bone, false, P);
			AddPart(this, Root, EArtShape::Sphere, FVector(13.f, Y * 6.f, 209.f), FVector(3.f), FRotator::ZeroRotator, FLinearColor(0.9f, 0.1f, 0.05f) * 2.f, EArtMat::Glow, false, P);
		}
		for (int32 k = 0; k < 3; ++k)
		{
			AddPart(this, Root, EArtShape::Cylinder, FVector(0.f, 0.f, 150.f - k * 18.f), FVector(3.f, 3.f, 30.f), FRotator(0.f, 0.f, 90.f + k * 25.f), BoneColor * 0.9f, EArtMat::Bone, false, P);
		}
		Light->SetRelativeLocation(FVector(30.f, 0.f, 200.f));
		Light->AttenuationRadius = 500.f;
		Light->LightColor = FColor(255, 40, 25);
		LightBase = 8.f;
		break;

	case EPropKind::BarrelFire:
		// Бочка с огнём посреди посёлка — у неё можно погреться
		AddPart(this, Root, EArtShape::Cylinder, FVector(0.f, 0.f, 45.f), FVector(60.f, 60.f, 90.f), FRotator::ZeroRotator, FLinearColor(0.25f, 0.12f, 0.08f), EArtMat::Plain, true, P);
		AddPart(this, Root, EArtShape::Cylinder, FVector(0.f, 0.f, 70.f), FVector(62.f, 62.f, 5.f), FRotator::ZeroRotator, Iron, EArtMat::Plain, false, P);
		AddPart(this, Root, EArtShape::Cone, FVector(0.f, 0.f, 115.f), FVector(45.f, 45.f, 60.f), FRotator::ZeroRotator, FireColor * 4.f, EArtMat::Glow, false, P);
		Light->SetRelativeLocation(FVector(0.f, 0.f, 150.f));
		Light->AttenuationRadius = 1500.f;
		Light->LightColor = FColor(255, 130, 55);
		LightBase = 70.f;
		break;

	case EPropKind::Lair:
	{
		// Логово: кольцо камней, кучи костей, рога, тёмная яма
		ClearTrees(GetWorld(), GetActorLocation(), 900.f);
		FRandomStream R(1234);
		for (int32 k = 0; k < 11; ++k)
		{
			const float A = k / 11.f * 2.f * PI + R.FRandRange(-0.15f, 0.15f);
			const float Dist = R.FRandRange(520.f, 650.f);
			const FVector Loc(FMath::Cos(A) * Dist, FMath::Sin(A) * Dist, 20.f);
			const float S = R.FRandRange(90.f, 190.f);
			AddPart(this, Root, EArtShape::Sphere, Loc, FVector(S * 1.2f, S, S * 0.9f), FRotator(0.f, R.FRandRange(0.f, 360.f), 0.f),
				FLinearColor(0.4f, 0.42f, 0.47f), EArtMat::Rock, true, P);
		}
		for (int32 k = 0; k < 26; ++k)
		{
			const float A = R.FRandRange(0.f, 2.f * PI);
			const float Dist = R.FRandRange(100.f, 450.f);
			AddPart(this, Root, EArtShape::Cylinder, FVector(FMath::Cos(A) * Dist, FMath::Sin(A) * Dist, 3.f),
				FVector(5.f, 5.f, R.FRandRange(25.f, 60.f)), FRotator(90.f, R.FRandRange(0.f, 360.f), 0.f), BoneColor, EArtMat::Bone, false, P);
		}
		for (int32 k = 0; k < 4; ++k)
		{
			const float A = k * 1.7f + 0.4f;
			AddPart(this, Root, EArtShape::Cube, FVector(FMath::Cos(A) * 300.f, FMath::Sin(A) * 300.f, 10.f),
				FVector(28.f, 22.f, 20.f), FRotator(0.f, k * 50.f, 15.f), BoneColor, EArtMat::Bone, false, P);
		}
		AddPart(this, Root, EArtShape::Cylinder, FVector(-150.f, 0.f, -2.f), FVector(260.f, 260.f, 8.f), FRotator::ZeroRotator, FLinearColor(0.02f, 0.02f, 0.02f), EArtMat::Plain, false, P);
		Light->SetRelativeLocation(FVector(0.f, 0.f, 250.f));
		Light->AttenuationRadius = 1200.f;
		Light->LightColor = FColor(120, 140, 255);
		LightBase = 6.f;
		break;
	}
	}
	Light->SetVisibility(LightBase > 0.f);
}

void AStoryProp::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (GetNetMode() == NM_DedicatedServer || LightBase <= 0.f)
	{
		return;
	}
	const float Time = GetWorld()->GetTimeSeconds();
	float Strength = Flicker(Time, Seed);
	if (Kind == EPropKind::BoneTotem)
	{
		Strength = 0.6f + 0.4f * FMath::Abs(FMath::Sin(Time * 0.8f + Seed)); // медленно «дышит»
	}
	Light->SetIntensity(LightBase * Strength);
}

// ================================================================ ACabin

ACabin::ACabin()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickInterval = 0.05f;
	bReplicates = true;
	bAlwaysRelevant = true;
	SetReplicatingMovement(false);

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent = Root;
	InteriorLight = MakeLight(this, Root, TEXT("InteriorLight"));
	InteriorLight->SetRelativeLocation(FVector(-60.f, -40.f, 200.f));
	InteriorLight->AttenuationRadius = 1000.f;
	InteriorLight->LightColor = FColor(255, 150, 70);
}

void ACabin::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ACabin, PorchDrop);
}

void ACabin::BeginPlay()
{
	Super::BeginPlay();
	ClearTrees(GetWorld(), GetActorLocation(), 1300.f);
	BuildCabin();
}

void ACabin::BuildCabin()
{
	using namespace HorrorArt;
	TArray<TObjectPtr<USceneComponent>>* P = &Parts;

	if (UStaticMesh* Mesh = FindUserMesh(TEXT("SM_Cabin")))
	{
		// Своя модель: дверь в +X, внутри 6 x 5 м, пол на высоте 0
		AddMesh(this, Root, Mesh, FVector::ZeroVector, FRotator::ZeroRotator, true, P);
	}
	else
	{
		const FLinearColor Logs(0.78f, 0.62f, 0.46f);
		const float WallZ = 55.f;      // стены от -150 до 260 см — закрывают щель на склоне
		const float WallH = 410.f;

		// Пол и фундамент
		AddPart(this, Root, EArtShape::Cube, FVector(0.f, 0.f, -160.f), FVector(660.f, 560.f, 320.f), FRotator::ZeroRotator, DarkWood, EArtMat::Planks, true, P);
		// Стены: задняя, боковые, передняя с дверным проёмом 160 см
		AddPart(this, Root, EArtShape::Cube, FVector(-310.f, 0.f, WallZ), FVector(22.f, 540.f, WallH), FRotator::ZeroRotator, Logs, EArtMat::Planks, true, P);
		for (const float Y : { -260.f, 260.f })
		{
			AddPart(this, Root, EArtShape::Cube, FVector(0.f, Y, WallZ), FVector(642.f, 22.f, WallH), FRotator::ZeroRotator, Logs, EArtMat::Planks, true, P);
		}
		for (const float Y : { -175.f, 175.f })
		{
			AddPart(this, Root, EArtShape::Cube, FVector(310.f, Y, WallZ), FVector(22.f, 190.f, WallH), FRotator::ZeroRotator, Logs, EArtMat::Planks, true, P);
		}
		AddPart(this, Root, EArtShape::Cube, FVector(310.f, 0.f, 237.f), FVector(22.f, 160.f, 46.f), FRotator::ZeroRotator, Logs, EArtMat::Planks, true, P);
		// Брёвна-венцы по углам — чтобы было видно, что сруб
		for (const float X : { -318.f, 318.f })
		{
			for (const float Y : { -268.f, 268.f })
			{
				AddPart(this, Root, EArtShape::Cylinder, FVector(X, Y, 120.f), FVector(30.f, 30.f, 290.f), FRotator::ZeroRotator, DarkWood, EArtMat::Bark, false, P);
			}
		}
		// Дверной косяк и приоткрытая дверь
		for (const float Y : { -84.f, 84.f })
		{
			AddPart(this, Root, EArtShape::Cube, FVector(322.f, Y, 105.f), FVector(10.f, 10.f, 214.f), FRotator::ZeroRotator, DarkWood, EArtMat::Planks, false, P);
		}
		AddPart(this, Root, EArtShape::Cube, FVector(250.f, -128.f, 104.f), FVector(8.f, 150.f, 204.f), FRotator(0.f, 62.f, 0.f), DarkWood, EArtMat::Door, false, P);

		// Двускатная крыша (конёк вдоль X) и фронтоны
		for (const float Side : { -1.f, 1.f })
		{
			AddPart(this, Root, EArtShape::Cube, FVector(0.f, Side * 158.f, 352.f), FVector(720.f, 370.f, 22.f), FRotator(0.f, 0.f, Side * 30.f),
				FLinearColor(0.5f, 0.45f, 0.42f), EArtMat::Roof, true, P);
		}
		for (const float X : { -310.f, 310.f })
		{
			AddPart(this, Root, EArtShape::Cube, FVector(X, 0.f, 290.f), FVector(20.f, 480.f, 60.f), FRotator::ZeroRotator, Logs, EArtMat::Planks, false, P);
			AddPart(this, Root, EArtShape::Cube, FVector(X, 0.f, 345.f), FVector(20.f, 300.f, 55.f), FRotator::ZeroRotator, Logs, EArtMat::Planks, false, P);
			AddPart(this, Root, EArtShape::Cube, FVector(X, 0.f, 395.f), FVector(20.f, 130.f, 50.f), FRotator::ZeroRotator, Logs, EArtMat::Planks, false, P);
		}
		// Труба над печью
		AddPart(this, Root, EArtShape::Cube, FVector(-250.f, -150.f, 400.f), FVector(55.f, 55.f, 180.f), FRotator::ZeroRotator, FLinearColor(0.55f, 0.4f, 0.35f), EArtMat::Brick, false, P);

		// Окна по бокам: светятся тёплым, когда горит печь
		for (const float Side : { -1.f, 1.f })
		{
			const float Y = Side * 272.f;
			Windows.Add(AddPart(this, Root, EArtShape::Cube, FVector(40.f, Y, 150.f), FVector(100.f, 4.f, 70.f), FRotator::ZeroRotator,
				FLinearColor(1.f, 0.55f, 0.2f) * 2.5f, EArtMat::Glow, false, P));
			AddPart(this, Root, EArtShape::Cube, FVector(40.f, Y + Side * 2.f, 150.f), FVector(6.f, 4.f, 76.f), FRotator::ZeroRotator, DarkWood, EArtMat::Plain, false, P);
			AddPart(this, Root, EArtShape::Cube, FVector(40.f, Y + Side * 2.f, 150.f), FVector(106.f, 4.f, 6.f), FRotator::ZeroRotator, DarkWood, EArtMat::Plain, false, P);
		}

		// Обстановка: стол, лавка, кровать, полка, шкуры на стенах, рога над дверью
		AddPart(this, Root, EArtShape::Cube, FVector(-95.f, 190.f, 74.f), FVector(130.f, 75.f, 6.f), FRotator::ZeroRotator, Wood, EArtMat::Planks, false, P);
		for (const float X : { -150.f, -40.f })
		{
			for (const float Y : { 160.f, 220.f })
			{
				AddPart(this, Root, EArtShape::Cube, FVector(X, Y, 36.f), FVector(7.f, 7.f, 72.f), FRotator::ZeroRotator, DarkWood, EArtMat::Plain, false, P);
			}
		}
		AddPart(this, Root, EArtShape::Cube, FVector(-95.f, 120.f, 22.f), FVector(110.f, 30.f, 44.f), FRotator::ZeroRotator, DarkWood, EArtMat::Planks, false, P);
		AddPart(this, Root, EArtShape::Cube, FVector(160.f, 185.f, 25.f), FVector(190.f, 90.f, 50.f), FRotator::ZeroRotator, DarkWood, EArtMat::Planks, false, P);
		AddPart(this, Root, EArtShape::Cube, FVector(150.f, 185.f, 53.f), FVector(160.f, 86.f, 8.f), FRotator::ZeroRotator, FLinearColor(0.45f, 0.08f, 0.06f), EArtMat::Plain, false, P);
		AddPart(this, Root, EArtShape::Cube, FVector(-300.f, 120.f, 170.f), FVector(20.f, 140.f, 6.f), FRotator::ZeroRotator, Wood, EArtMat::Planks, false, P);
		for (int32 k = 0; k < 4; ++k)
		{
			AddPart(this, Root, EArtShape::Cylinder, FVector(-300.f, 70.f + k * 32.f, 186.f), FVector(10.f, 10.f, 24.f), FRotator::ZeroRotator,
				FLinearColor(0.3f + 0.1f * k, 0.35f, 0.3f), EArtMat::Plain, false, P);
		}
		AddPart(this, Root, EArtShape::Cube, FVector(60.f, -246.f, 150.f), FVector(110.f, 4.f, 80.f), FRotator(0.f, 0.f, 0.f), FLinearColor(0.38f, 0.27f, 0.18f), EArtMat::Skin, false, P);
		AddPart(this, Root, EArtShape::Cube, FVector(-296.f, -20.f, 160.f), FVector(4.f, 90.f, 110.f), FRotator::ZeroRotator, FLinearColor(0.5f, 0.5f, 0.52f), EArtMat::Skin, false, P);
		for (const float Y : { -1.f, 1.f })
		{
			AddPart(this, Root, EArtShape::Cylinder, FVector(296.f, Y * 30.f, 240.f), FVector(4.f, 4.f, 50.f), FRotator(0.f, 0.f, Y * -50.f), BoneColor, EArtMat::Bone, false, P);
		}
	}

	// Крыльцо: ступени или пандус до земли перед дверью
	const float Drop = FMath::Clamp(PorchDrop, 0.f, 300.f);
	if (Drop > 15.f)
	{
		const float Len = FMath::Max(Drop * 2.2f, 140.f);
		const float Angle = FMath::RadiansToDegrees(FMath::Atan2(Drop, Len));
		const float Slab = FMath::Sqrt(Len * Len + Drop * Drop);
		AddPart(this, Root, EArtShape::Cube, FVector(330.f + Len * 0.5f, 0.f, -Drop * 0.5f - 10.f), FVector(Slab + 20.f, 180.f, 20.f),
			FRotator(-Angle, 0.f, 0.f), DarkWood, EArtMat::Planks, true, P);
	}
	else
	{
		HorrorArt::AddPart(this, Root, EArtShape::Cube, FVector(380.f, 0.f, -10.f), FVector(120.f, 180.f, 20.f), FRotator::ZeroRotator, DarkWood, EArtMat::Planks, true, P);
	}
}

bool ACabin::IsInside(const FVector& WorldLocation) const
{
	const FVector Local = GetActorTransform().InverseTransformPosition(WorldLocation);
	return FMath::Abs(Local.X) < 305.f && FMath::Abs(Local.Y) < 255.f && Local.Z > -80.f && Local.Z < 320.f;
}

bool ACabin::IsWarmInside(const FVector& WorldLocation) const
{
	const AHorrorGameState* Story = GetWorld() ? GetWorld()->GetGameState<AHorrorGameState>() : nullptr;
	return Story && Story->IsFireBurning() && IsInside(WorldLocation);
}

void ACabin::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	const AHorrorGameState* Story = GetWorld()->GetGameState<AHorrorGameState>();
	const bool bWarm = Story && Story->IsFireBurning();
	if (bWarm != bWasWarm || !bVisualSet)
	{
		bWasWarm = bWarm;
		bVisualSet = true;
		for (UStaticMeshComponent* Window : Windows)
		{
			if (Window)
			{
				Window->SetVisibility(bWarm);
			}
		}
		InteriorLight->SetVisibility(bWarm);
	}
	if (bWarm)
	{
		const float Strength = FMath::Clamp(Story->FireFuel / 25.f, 0.3f, 1.f);
		InteriorLight->SetIntensity(35.f * Strength * Flicker(GetWorld()->GetTimeSeconds(), 7.7f));
	}
}
