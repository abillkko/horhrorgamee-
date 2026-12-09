#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "HorrorPlayerController.generated.h"

class SWidget;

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

	void ShowMenu(bool bMainMenu, const FString& Message = FString());
	void HideMenu();
	bool IsMenuOpen() const { return MenuWidget.IsValid(); }
	bool IsMainMenu() const { return bMainMenuOpen; }

	void HostGame();
	void JoinGame(const FString& Address);
	void LeaveToMenu();
	void QuitGame();

	static FString LoadLastIp();

private:
	void TogglePauseMenu();

	TSharedPtr<SWidget> MenuWidget;
	bool bMainMenuOpen = false;
};
