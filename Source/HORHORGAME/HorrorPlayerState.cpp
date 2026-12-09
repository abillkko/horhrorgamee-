#include "HorrorPlayerState.h"

#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Net/UnrealNetwork.h"

void AHorrorPlayerState::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AHorrorPlayerState, ColorIndex);
	DOREPLIFETIME(AHorrorPlayerState, bTaken);
}

void AHorrorPlayerState::SetTaken()
{
	bTaken = true;
	OnRep_Taken(); // на listen-сервере OnRep сам не вызывается
}

void AHorrorPlayerState::OnRep_Taken()
{
	UWorld* World = GetWorld();
	if (!bTaken || !World || !GetUniqueId().IsValid())
	{
		return;
	}
	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		APlayerController* PC = It->Get();
		if (!PC || !PC->IsLocalController())
		{
			continue;
		}
		const AHorrorPlayerState* Mine = PC->GetPlayerState<AHorrorPlayerState>();
		if (Mine && Mine != this && !Mine->IsTaken())
		{
			PC->GameplayMutePlayer(GetUniqueId());
		}
	}
}

FLinearColor AHorrorPlayerState::GetParkaColor(int32 Index)
{
	static const FLinearColor Colors[] = {
		FLinearColor(0.75f, 0.12f, 0.08f), // красная
		FLinearColor(0.12f, 0.28f, 0.75f), // синяя
		FLinearColor(0.85f, 0.62f, 0.08f), // жёлтая
		FLinearColor(0.15f, 0.55f, 0.22f), // зелёная
	};
	return Colors[((Index % 4) + 4) % 4];
}
