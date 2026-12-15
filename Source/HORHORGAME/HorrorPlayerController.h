#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "HorrorPlayerController.generated.h"

class SWidget;
class AHorrorPlayerState;

/** Управляет меню: главное (на старте игры) и пауза по Esc. */
UCLASS()
class HORHORGAME_API AHorrorPlayerController : public APlayerController
{
	GENERATED_BODY()

public:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void SetupInputComponent() override;
	virtual void PlayerTick(float DeltaTime) override;

	UFUNCTION(Client, Unreliable)
	void ClientSpeech(AHorrorPlayerState* Source, const TArray<uint8>& Data);

	void ShowMenu(bool bMainMenu, const FString& Message = FString());
	void HideMenu();
	bool IsMenuOpen() const { return MenuWidget.IsValid(); }
	bool IsMainMenu() const { return bMainMenuOpen; }

	void HostGame(bool bAsMonster = false);
	void JoinGame(const FString& Address, bool bAsMonster = false);
	void LeaveToMenu();
	void QuitGame();

	static FString LoadLastIp();

	/** Сервер → этому игроку: показать записку/дневник. */
	UFUNCTION(Client, Reliable)
	void ClientShowReadable(const FString& Title, const FString& Body);

	bool IsReadableOpen() const { return ReadableWidget.IsValid(); }
	void CloseReadable();

private:
	void TogglePauseMenu();
	void ToggleMic();
	void ToggleEcho();

	TSharedPtr<SWidget> MenuWidget;
	TSharedPtr<SWidget> ReadableWidget;
	FVector ReadableOpenedAt = FVector::ZeroVector;
	bool bMainMenuOpen = false;
};
