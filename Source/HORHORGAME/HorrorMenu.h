#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"

class AHorrorPlayerController;
class SEditableTextBox;
class SVerticalBox;
class SWidgetSwitcher;

/**
 * Меню на чистом Slate (без ассетов).
 *  Главное: Создать игру · Подключиться · Как играть · Настройки · Выход.
 *  Пауза (Esc): задача главы · Записки · Как играть · Настройки · В главное меню · Выход.
 * Слева кнопки, справа — страница выбранного раздела.
 */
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
	enum EPage : int32 { Home, Join, HowTo, Settings, Notes };

	TSharedRef<SWidget> MakeButton(const FText& Label, TFunction<void()> OnClick, bool bAccent = false);
	TSharedRef<SWidget> MakeText(const FText& Text, int32 Size, const FLinearColor& Color, bool bBold = false);
	TSharedRef<SWidget> MakeHomePage(const FString& Message);
	TSharedRef<SWidget> MakeJoinPage();
	TSharedRef<SWidget> MakeHowToPage();
	TSharedRef<SWidget> MakeSettingsPage();
	TSharedRef<SWidget> MakeNotesPage();
	TSharedRef<SWidget> MakeSlider(const FText& Label, TFunction<float()> Get, TFunction<void(float)> Set,
		float Min, float Max, TFunction<FText(float)> Format);
	void ShowPage(EPage Page);
	void OnSettingsChanged();

	TWeakObjectPtr<AHorrorPlayerController> Owner;
	TSharedPtr<SWidgetSwitcher> Pages;
	TSharedPtr<SEditableTextBox> IpBox;
	bool bMainMenu = true;
	int32 CurrentPage = Home;
};

/** Записка / дневник поверх экрана. Не мешает ходить; закрывается E, Esc или если отойти. */
class SHorrorReadable : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SHorrorReadable) {}
		SLATE_ARGUMENT(FString, Title)
		SLATE_ARGUMENT(FString, Body)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
};
