#include "HorrorPlayerController.h"

#include "HorrorGameInstance.h"
#include "HorrorMenu.h"
#include "HorrorPlayerState.h"
#include "HorrorSettings.h"
#include "GameFramework/Pawn.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Misc/CommandLine.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/Parse.h"
#include "TimerManager.h"
#include "Widgets/SWeakWidget.h"

DEFINE_LOG_CATEGORY_STATIC(LogHorrorMenu, Log, All);

namespace
{
	const TCHAR* MenuSection = TEXT("HorrorMenu");
}

void AHorrorPlayerController::BeginPlay()
{
	Super::BeginPlay();
	if (IsLocalController())
	{
		FHorrorSettings::Get().ApplyAudio(this);
	}
	if (IsLocalController() && UHorrorGameInstance::IsMenuWorld(GetWorld()))
	{
		FString Error;
		if (UHorrorGameInstance* GI = GetGameInstance<UHorrorGameInstance>())
		{
			Error = GI->ConsumeNetworkError();
		}
		ShowMenu(true, Error);

		// Тест собранной игры: Shipping игнорирует карту/IP из командной строки,
		// поэтому жмём кнопки меню из кода: -AutoHost или -AutoJoin=IP (один раз за запуск)
		static bool bAutoMenuDone = false;
		const TCHAR* Cmd = FCommandLine::Get();
		FString JoinIp;
		const bool bAutoHost = FParse::Param(Cmd, TEXT("AutoHost"));
		const bool bAutoMonster = FParse::Param(Cmd, TEXT("AutoMonster"));
		const bool bAutoJoin = FParse::Value(Cmd, TEXT("AutoJoin="), JoinIp);
		if (!bAutoMenuDone && (bAutoHost || bAutoJoin))
		{
			bAutoMenuDone = true;
			FTimerHandle Handle;
			GetWorldTimerManager().SetTimer(Handle, [this, bAutoHost, bAutoMonster, JoinIp]()
			{
				if (bAutoHost)
				{
					HostGame(bAutoMonster);
				}
				else
				{
					JoinGame(JoinIp, bAutoMonster);
				}
			}, 1.f, false);
		}
	}
}

void AHorrorPlayerController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	HideMenu();
	CloseReadable();
	Super::EndPlay(EndPlayReason);
}

void AHorrorPlayerController::SetupInputComponent()
{
	Super::SetupInputComponent();
	InputComponent->BindKey(EKeys::V, IE_Pressed, this, &AHorrorPlayerController::ToggleMic);
	InputComponent->BindKey(EKeys::B, IE_Pressed, this, &AHorrorPlayerController::ToggleEcho);
	InputComponent->BindKey(EKeys::Escape, IE_Pressed, this, &AHorrorPlayerController::TogglePauseMenu);
}

void AHorrorPlayerController::ToggleMic()
{
	if (AHorrorPlayerState* PS = GetPlayerState<AHorrorPlayerState>()) PS->ToggleMic();
}

void AHorrorPlayerController::ToggleEcho()
{
	if (AHorrorPlayerState* PS = GetPlayerState<AHorrorPlayerState>()) PS->ToggleEcho();
}

void AHorrorPlayerController::ClientSpeech_Implementation(AHorrorPlayerState* Source, const TArray<uint8>& Data)
{
	if (IsValid(Source)) Source->PlayPacket(Data);
}

void AHorrorPlayerController::PlayerTick(float DeltaTime)
{
	Super::PlayerTick(DeltaTime);
	// За главным меню камера медленно оглядывается по сторонам
	if (bMainMenuOpen)
	{
		FRotator Rot = GetControlRotation();
		Rot.Yaw += DeltaTime * 3.f;
		Rot.Pitch = -4.f;
		SetControlRotation(Rot);
	}
	// Отошёл от места, где читал, — записка закрывается сама
	if (ReadableWidget.IsValid() && GetPawn() && FVector::Dist(GetPawn()->GetActorLocation(), ReadableOpenedAt) > 350.f)
	{
		CloseReadable();
	}
}

void AHorrorPlayerController::ClientShowReadable_Implementation(const FString& Title, const FString& Body)
{
	if (!GEngine || !GEngine->GameViewport)
	{
		return;
	}
	CloseReadable();
	TSharedRef<SHorrorReadable> Widget = SNew(SHorrorReadable).Title(Title).Body(Body);
	ReadableWidget = Widget;
	ReadableOpenedAt = GetPawn() ? GetPawn()->GetActorLocation() : FVector::ZeroVector;
	GEngine->GameViewport->AddViewportWidgetContent(Widget, 50);
	UE_LOG(LogHorrorMenu, Display, TEXT("Readable shown: %s"), *Title);
}

void AHorrorPlayerController::CloseReadable()
{
	if (ReadableWidget.IsValid())
	{
		if (GEngine && GEngine->GameViewport)
		{
			GEngine->GameViewport->RemoveViewportWidgetContent(ReadableWidget.ToSharedRef());
		}
		ReadableWidget.Reset();
	}
}

void AHorrorPlayerController::TogglePauseMenu()
{
	if (ReadableWidget.IsValid() && !IsMenuOpen())
	{
		CloseReadable(); // Esc сначала закрывает записку
		return;
	}
	if (IsMenuOpen())
	{
		if (!bMainMenuOpen)
		{
			HideMenu();
		}
	}
	else
	{
		ShowMenu(false);
	}
}

void AHorrorPlayerController::ShowMenu(bool bMainMenu, const FString& Message)
{
	if (!IsLocalController() || !GEngine || !GEngine->GameViewport)
	{
		return;
	}
	HideMenu();
	TSharedRef<SHorrorMenu> Menu = SNew(SHorrorMenu)
		.bMainMenu(bMainMenu)
		.Owner(this)
		.Message(Message);
	MenuWidget = Menu;
	bMainMenuOpen = bMainMenu;
	GEngine->GameViewport->AddViewportWidgetContent(Menu, 100);

	FInputModeUIOnly Mode;
	Mode.SetWidgetToFocus(Menu);
	Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
	SetInputMode(Mode);
	SetShowMouseCursor(true);
	UE_LOG(LogHorrorMenu, Display, TEXT("Menu shown (main=%d)"), bMainMenu ? 1 : 0);
}

void AHorrorPlayerController::HideMenu()
{
	if (!MenuWidget.IsValid())
	{
		return;
	}
	if (GEngine && GEngine->GameViewport)
	{
		GEngine->GameViewport->RemoveViewportWidgetContent(MenuWidget.ToSharedRef());
	}
	MenuWidget.Reset();
	bMainMenuOpen = false;
	if (IsLocalController())
	{
		SetInputMode(FInputModeGameOnly());
		SetShowMouseCursor(false);
	}
}

FString AHorrorPlayerController::LoadLastIp()
{
	FString Ip = TEXT("127.0.0.1");
	GConfig->GetString(MenuSection, TEXT("LastIp"), Ip, GGameUserSettingsIni);
	return Ip;
}

void AHorrorPlayerController::HostGame(bool bAsMonster)
{
	UE_LOG(LogHorrorMenu, Display, TEXT("Hosting a game%s"), bAsMonster ? TEXT(" as the skinwalker") : TEXT(""));
	HideMenu();
	UGameplayStatics::OpenLevel(this, FName(UHorrorGameInstance::MapPath()), true, bAsMonster ? TEXT("listen?Monster=1") : TEXT("listen"));
}

void AHorrorPlayerController::JoinGame(const FString& Address, bool bAsMonster)
{
	const FString Ip = Address.TrimStartAndEnd();
	if (Ip.IsEmpty())
	{
		return;
	}
	GConfig->SetString(MenuSection, TEXT("LastIp"), *Ip, GGameUserSettingsIni);
	GConfig->Flush(false, GGameUserSettingsIni);
	UE_LOG(LogHorrorMenu, Display, TEXT("Joining %s"), *Ip);
	HideMenu();
	ClientTravel(bAsMonster ? Ip + TEXT("?Monster=1") : Ip, TRAVEL_Absolute);
}

void AHorrorPlayerController::LeaveToMenu()
{
	HideMenu();
	UGameplayStatics::OpenLevel(this, FName(UHorrorGameInstance::MapPath()), true);
}

void AHorrorPlayerController::QuitGame()
{
	UKismetSystemLibrary::QuitGame(this, this, EQuitPreference::Quit, false);
}
