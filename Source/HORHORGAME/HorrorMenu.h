#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"

class AHorrorPlayerController;
class SEditableTextBox;
class SVerticalBox;

/** Меню на чистом Slate (без ассетов): главное — создать игру / подключиться, и пауза по Esc. */
class SHorrorMenu : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SHorrorMenu) : _bMainMenu(true) {}
		SLATE_ARGUMENT(bool, bMainMenu)
		SLATE_ARGUMENT(TWeakObjectPtr<AHorrorPlayerController>, Owner)
		SLATE_ARGUMENT(FString, Message)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	virtual bool SupportsKeyboardFocus() const override { return true; }
	virtual FReply OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent) override;

	/** Адрес этого компьютера в локальной сети — его хост называет друзьям. */
	static FString GetLocalIp();

private:
	void AddButton(const FText& Label, TFunction<void()> OnClick);
	void AddText(const FText& Text, int32 Size, const FLinearColor& Color, float TopPadding = 6.f);

	TWeakObjectPtr<AHorrorPlayerController> Owner;
	TSharedPtr<SVerticalBox> Box;
	TSharedPtr<SEditableTextBox> IpBox;
	bool bMainMenu = true;
};
