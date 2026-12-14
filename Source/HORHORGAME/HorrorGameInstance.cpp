#include "HorrorGameInstance.h"

#include "HorrorArt.h"
#include "Engine/Engine.h"
#include "Misc/Paths.h"
#include "Engine/World.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

void UHorrorGameInstance::Init()
{
	Super::Init();
	if (GEngine)
	{
		GEngine->OnNetworkFailure().AddUObject(this, &UHorrorGameInstance::OnNetworkFailure);
		GEngine->OnTravelFailure().AddUObject(this, &UHorrorGameInstance::OnTravelFailure);
	}
	// -DumpSfx: все звуки игры в Saved/SfxPreview/*.wav
	if (FParse::Param(FCommandLine::Get(), TEXT("DumpSfx")))
	{
		HorrorArt::DumpSfx(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("SfxPreview")));
	}
}

bool UHorrorGameInstance::IsMenuWorld(const UWorld* World)
{
	if (!World || World->IsPlayInEditor() || World->GetNetMode() != NM_Standalone)
	{
		return false;
	}
	const TCHAR* Cmd = FCommandLine::Get();
	if (FParse::Param(Cmd, TEXT("ShowMenu")))
	{
		return true;
	}
	return !FParse::Param(Cmd, TEXT("AutoShot")) && !World->URL.HasOption(TEXT("solo"));
}

FString UHorrorGameInstance::ConsumeNetworkError()
{
	FString Result = MoveTemp(LastNetworkError);
	LastNetworkError.Reset();
	return Result;
}

void UHorrorGameInstance::OnNetworkFailure(UWorld* World, UNetDriver* NetDriver, ENetworkFailure::Type Type, const FString& Error)
{
	switch (Type)
	{
	case ENetworkFailure::ConnectionLost:
	case ENetworkFailure::ConnectionTimeout:
		LastNetworkError = TEXT("Связь с хостом потеряна.");
		break;
	case ENetworkFailure::PendingConnectionFailure:
		LastNetworkError = TEXT("Не удалось подключиться. Проверь IP и что хост создал игру.");
		break;
	default:
		LastNetworkError = FString::Printf(TEXT("Ошибка сети: %s"), *Error);
		break;
	}
}

void UHorrorGameInstance::OnTravelFailure(UWorld* World, ETravelFailure::Type Type, const FString& Error)
{
	LastNetworkError = FString::Printf(TEXT("Не удалось подключиться: %s"), *Error);
}
