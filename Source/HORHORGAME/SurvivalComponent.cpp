#include "SurvivalComponent.h"

#include "HorrorCharacter.h"
#include "StoryActors.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerState.h"
#include "Engine/World.h"
#include "Net/UnrealNetwork.h"

USurvivalComponent::USurvivalComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickInterval = 0.2f;
	SetIsReplicatedByDefault(true);
}

void USurvivalComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(USurvivalComponent, Cold);
	DOREPLIFETIME(USurvivalComponent, Sanity);
	DOREPLIFETIME(USurvivalComponent, bNearHeat);
}

void USurvivalComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	if (!GetOwner() || !GetOwner()->HasAuthority())
	{
		return;
	}

	// Тепло: бочка с огнём, натопленная хижина, факел в руке
	const AHorrorCharacter* Me = Cast<AHorrorCharacter>(GetOwner());
	bNearHeat = false;
	if (Me && !Me->IsInCar())
	{
		bNearHeat = Me->HasTorch();
		for (TActorIterator<AStoryProp> It(GetWorld()); It && !bNearHeat; ++It)
		{
			bNearHeat = It->IsHeatSource() && FVector::Dist(It->GetActorLocation(), Me->GetActorLocation()) < 450.f;
		}
		for (TActorIterator<ACabin> It(GetWorld()); It && !bNearHeat; ++It)
		{
			bNearHeat = It->IsWarmInside(Me->GetActorLocation());
		}
	}

	// Холод
	if (bNearHeat)
	{
		AddCold(-WarmUpPerSecond * DeltaTime);
		AddSanity(SanityRegenTogetherPerSecond * DeltaTime); // у огня и на душе спокойнее
	}
	else
	{
		// В машине ветра нет — мёрзнешь заметно медленнее
		const AHorrorCharacter* Character = Cast<AHorrorCharacter>(GetOwner());
		const float Shelter = Character && Character->IsInCar() ? 0.4f : 1.f;
		AddCold(ColdGainPerSecond * Shelter * DeltaTime);
	}

	// Рассудок: в одиночку и на морозе он тает быстрее
	const bool bTogether = IsAnyCompanionNearby();
	if (bTogether)
	{
		AddSanity(SanityRegenTogetherPerSecond * DeltaTime);
	}
	else
	{
		const float ColdMultiplier = 1.f + GetColdAlpha();
		AddSanity(-SanityLossAlonePerSecond * ColdMultiplier * DeltaTime);
	}
}

void USurvivalComponent::AddSanity(float Delta)
{
	Sanity = FMath::Clamp(Sanity + Delta, 0.f, 100.f);
}

void USurvivalComponent::AddCold(float Delta)
{
	Cold = FMath::Clamp(Cold + Delta, 0.f, 100.f);
}

bool USurvivalComponent::IsAnyCompanionNearby() const
{
	const APawn* MyPawn = Cast<APawn>(GetOwner());
	const UWorld* World = GetWorld();
	if (!MyPawn || !World || !World->GetGameState())
	{
		return false;
	}

	const float RadiusSq = FMath::Square(CompanionRadius);
	for (const APlayerState* PS : World->GetGameState()->PlayerArray)
	{
		const APawn* Other = PS ? PS->GetPawn() : nullptr;
		if (Other && Other != MyPawn && Other->IsA(AHorrorCharacter::StaticClass()) &&
			FVector::DistSquared(Other->GetActorLocation(), MyPawn->GetActorLocation()) <= RadiusSq)
		{
			return true;
		}
	}
	return false;
}
