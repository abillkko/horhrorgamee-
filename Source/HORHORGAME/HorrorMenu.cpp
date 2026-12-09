#include "HorrorMenu.h"

#include "HorrorPlayerController.h"
#include "IPAddress.h"
#include "SocketSubsystem.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "HorrorMenu"

namespace
{
	const FLinearColor TextColor(0.86f, 0.86f, 0.82f);
	const FLinearColor DimColor(0.55f, 0.58f, 0.62f);
	const FLinearColor BloodColor(0.85f, 0.12f, 0.08f);
	const FLinearColor ButtonColor(0.05f, 0.06f, 0.08f, 0.92f);
}

FString SHorrorMenu::GetLocalIp()
{
	ISocketSubsystem* Sockets = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM);
	if (!Sockets)
	{
		return TEXT("?");
	}
	bool bCanBind = false;
	TSharedRef<FInternetAddr> Addr = Sockets->GetLocalHostAddr(*GLog, bCanBind);
	return Addr->IsValid() ? Addr->ToString(false) : TEXT("?");
}

void SHorrorMenu::AddText(const FText& Text, int32 Size, const FLinearColor& Color, float TopPadding)
{
	Box->AddSlot().AutoHeight().Padding(0.f, TopPadding, 0.f, 0.f)
	[
		SNew(STextBlock)
		.Text(Text)
		.Font(FCoreStyle::GetDefaultFontStyle(Size >= 30 ? "Bold" : "Regular", Size))
		.ColorAndOpacity(Color)
		.AutoWrapText(true)
	];
}

void SHorrorMenu::AddButton(const FText& Label, TFunction<void()> OnClick)
{
	Box->AddSlot().AutoHeight().Padding(0.f, 8.f, 0.f, 0.f)
	[
		SNew(SBox).WidthOverride(380.f).HeightOverride(54.f)
		[
			SNew(SButton)
			.ButtonColorAndOpacity(ButtonColor)
			.HAlign(HAlign_Left)
			.VAlign(VAlign_Center)
			.ContentPadding(FMargin(18.f, 0.f))
			.OnClicked_Lambda([OnClick]()
			{
				OnClick();
				return FReply::Handled();
			})
			[
				SNew(STextBlock)
				.Text(Label)
				.Font(FCoreStyle::GetDefaultFontStyle("Bold", 22))
				.ColorAndOpacity(TextColor)
			]
		]
	];
}

void SHorrorMenu::Construct(const FArguments& InArgs)
{
	Owner = InArgs._Owner;
	bMainMenu = InArgs._bMainMenu;
	TWeakObjectPtr<AHorrorPlayerController> PC = Owner;

	ChildSlot
	[
		SNew(SBorder)
		.BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
		.BorderBackgroundColor(FLinearColor(0.f, 0.f, 0.f, bMainMenu ? 0.45f : 0.65f))
		.Padding(FMargin(90.f, 60.f))
		.HAlign(HAlign_Left)
		.VAlign(VAlign_Center)
		[
			SNew(SBox).WidthOverride(620.f)
			[
				SAssignNew(Box, SVerticalBox)
			]
		]
	];

	if (bMainMenu)
	{
		AddText(LOCTEXT("Title", "HORHORGAME"), 58, BloodColor, 0.f);
		AddText(LOCTEXT("Subtitle", "Кооперативный хоррор на 2–4 игрока. Держитесь вместе."), 16, DimColor, 0.f);
		Box->AddSlot().AutoHeight().Padding(0.f, 18.f, 0.f, 0.f)[SNullWidget::NullWidget];

		AddButton(LOCTEXT("Host", "Создать игру"), [PC]() { if (PC.IsValid()) PC->HostGame(); });

		// Подключение по IP
		Box->AddSlot().AutoHeight().Padding(0.f, 22.f, 0.f, 0.f)
		[
			SNew(STextBlock)
			.Text(LOCTEXT("IpLabel", "IP хоста:"))
			.Font(FCoreStyle::GetDefaultFontStyle("Regular", 15))
			.ColorAndOpacity(DimColor)
		];
		Box->AddSlot().AutoHeight().Padding(0.f, 4.f, 0.f, 0.f)
		[
			SNew(SBox).WidthOverride(380.f).HeightOverride(46.f)
			[
				SAssignNew(IpBox, SEditableTextBox)
				.Text(FText::FromString(AHorrorPlayerController::LoadLastIp()))
				.HintText(LOCTEXT("IpHint", "например 192.168.1.5"))
				.Font(FCoreStyle::GetDefaultFontStyle("Regular", 20))
				.OnTextCommitted_Lambda([PC](const FText& Text, ETextCommit::Type Commit)
				{
					if (Commit == ETextCommit::OnEnter && PC.IsValid())
					{
						PC->JoinGame(Text.ToString());
					}
				})
			]
		];
		TSharedPtr<SEditableTextBox> Ip = IpBox;
		AddButton(LOCTEXT("Join", "Подключиться"), [PC, Ip]()
		{
			if (PC.IsValid() && Ip.IsValid())
			{
				PC->JoinGame(Ip->GetText().ToString());
			}
		});
		AddButton(LOCTEXT("Quit", "Выход"), [PC]() { if (PC.IsValid()) PC->QuitGame(); });

		if (!InArgs._Message.IsEmpty())
		{
			AddText(FText::FromString(InArgs._Message), 16, BloodColor, 18.f);
		}
		AddText(FText::Format(LOCTEXT("Help",
			"Хост жмёт «Создать игру», друзья вводят его IP и жмут «Подключиться».\n"
			"Твой IP в локальной сети: {0} (порт 7777, UDP).\n"
			"Через интернет: общая сеть Radmin VPN / ZeroTier или проброс порта 7777."),
			FText::FromString(GetLocalIp())), 14, DimColor, 22.f);
	}
	else
	{
		AddText(LOCTEXT("Paused", "Пауза"), 44, TextColor, 0.f);
		AddButton(LOCTEXT("Resume", "Продолжить"), [PC]() { if (PC.IsValid()) PC->HideMenu(); });
		AddButton(LOCTEXT("Leave", "Выйти в главное меню"), [PC]() { if (PC.IsValid()) PC->LeaveToMenu(); });
		AddButton(LOCTEXT("QuitGame", "Выйти из игры"), [PC]() { if (PC.IsValid()) PC->QuitGame(); });
		if (PC.IsValid() && PC->GetNetMode() == NM_ListenServer)
		{
			AddText(FText::Format(LOCTEXT("HostIp", "Ты хост. Друзьям нужен твой IP: {0}"),
				FText::FromString(GetLocalIp())), 15, DimColor, 22.f);
		}
		AddText(LOCTEXT("Controls",
			"WASD — идти, Shift — бег, F — фонарик, E — действие / сесть в машину.\n"
			"В машине: W/S — газ и тормоз, A/D — руль, E — выйти."), 14, DimColor, 14.f);
	}
}

FReply SHorrorMenu::OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent)
{
	if (!bMainMenu && InKeyEvent.GetKey() == EKeys::Escape && Owner.IsValid())
	{
		Owner->HideMenu();
		return FReply::Handled();
	}
	return SCompoundWidget::OnKeyDown(MyGeometry, InKeyEvent);
}

#undef LOCTEXT_NAMESPACE
