#include "HorrorMenu.h"

#include "HorrorCharacter.h"
#include "HorrorGameState.h"
#include "HorrorPlayerController.h"
#include "HorrorSettings.h"
#include "StoryText.h"
#include "Brushes/SlateColorBrush.h"
#include "IPAddress.h"
#include "Engine/NetDriver.h"
#include "SocketSubsystem.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SSlider.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SSpacer.h"
#include "Widgets/Layout/SWidgetSwitcher.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "HorrorMenu"

namespace
{
	const FLinearColor TextColor(0.88f, 0.87f, 0.83f);
	const FLinearColor DimColor(0.55f, 0.58f, 0.62f);
	const FLinearColor BloodColor(0.82f, 0.1f, 0.07f);
	const FLinearColor PanelColor(0.02f, 0.025f, 0.035f, 0.82f);
	const FLinearColor PaperColor(0.86f, 0.82f, 0.72f, 0.97f);
	const FLinearColor InkColor(0.12f, 0.09f, 0.07f);

	const FButtonStyle& MenuButtonStyle(bool bAccent)
	{
		static FButtonStyle Normal;
		static FButtonStyle Accent;
		static bool bInit = false;
		if (!bInit)
		{
			bInit = true;
			Normal = FButtonStyle()
				.SetNormal(FSlateColorBrush(FLinearColor(0.04f, 0.045f, 0.06f, 0.88f)))
				.SetHovered(FSlateColorBrush(FLinearColor(0.32f, 0.05f, 0.04f, 0.95f)))
				.SetPressed(FSlateColorBrush(FLinearColor(0.55f, 0.07f, 0.05f, 1.f)))
				.SetNormalPadding(FMargin(0.f))
				.SetPressedPadding(FMargin(0.f, 1.f, 0.f, 0.f));
			Accent = FButtonStyle(Normal)
				.SetNormal(FSlateColorBrush(FLinearColor(0.38f, 0.05f, 0.04f, 0.92f)))
				.SetHovered(FSlateColorBrush(FLinearColor(0.62f, 0.08f, 0.06f, 1.f)));
		}
		return bAccent ? Accent : Normal;
	}

	FSlateFontInfo Font(int32 Size, bool bBold = false)
	{
		return FCoreStyle::GetDefaultFontStyle(bBold ? "Bold" : "Regular", Size);
	}

	const FSlateBrush* White()
	{
		return FCoreStyle::Get().GetBrush("WhiteBrush");
	}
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

TSharedRef<SWidget> SHorrorMenu::MakeText(const FText& Text, int32 Size, const FLinearColor& Color, bool bBold)
{
	return SNew(STextBlock).Text(Text).Font(Font(Size, bBold)).ColorAndOpacity(Color).AutoWrapText(true);
}

TSharedRef<SWidget> SHorrorMenu::MakeButton(const FText& Label, TFunction<void()> OnClick, bool bAccent)
{
	return SNew(SBox).WidthOverride(330.f).HeightOverride(50.f).Padding(FMargin(0.f, 0.f, 0.f, 6.f))
	[
		SNew(SButton)
		.ButtonStyle(&MenuButtonStyle(bAccent))
		.HAlign(HAlign_Left)
		.VAlign(VAlign_Center)
		.ContentPadding(FMargin(20.f, 0.f))
		.OnClicked_Lambda([OnClick]()
		{
			OnClick();
			return FReply::Handled();
		})
		[
			SNew(STextBlock).Text(Label).Font(Font(19, true)).ColorAndOpacity(TextColor)
		]
	];
}

void SHorrorMenu::ShowPage(EPage Page)
{
	CurrentPage = Page;
	if (Pages.IsValid())
	{
		Pages->SetActiveWidgetIndex(Page);
	}
}

void SHorrorMenu::Construct(const FArguments& InArgs)
{
	Owner = InArgs._Owner;
	bMainMenu = InArgs._bMainMenu;
	TWeakObjectPtr<AHorrorPlayerController> PC = Owner;

	TSharedRef<SVerticalBox> Buttons = SNew(SVerticalBox);
	auto AddButton = [this, &Buttons](const FText& Label, TFunction<void()> OnClick, bool bAccent = false)
	{
		Buttons->AddSlot().AutoHeight()[MakeButton(Label, OnClick, bAccent)];
	};

	if (bMainMenu)
	{
		AddButton(LOCTEXT("Host", "Создать игру"), [PC]() { if (PC.IsValid()) PC->HostGame(); }, true);
		AddButton(LOCTEXT("HostMonster", "Создать игру за скинволкера"), [PC]() { if (PC.IsValid()) PC->HostGame(true); });
		AddButton(LOCTEXT("JoinBtn", "Подключиться"), [this]() { ShowPage(Join); });
		AddButton(LOCTEXT("HowToBtn", "Как играть"), [this]() { ShowPage(HowTo); });
		AddButton(LOCTEXT("SettingsBtn", "Настройки"), [this]() { ShowPage(Settings); });
		AddButton(LOCTEXT("Quit", "Выход"), [PC]() { if (PC.IsValid()) PC->QuitGame(); });
	}
	else
	{
		AddButton(LOCTEXT("Resume", "Продолжить"), [PC]() { if (PC.IsValid()) PC->HideMenu(); }, true);
		AddButton(LOCTEXT("NotesBtn", "Записки и дневник"), [this]() { ShowPage(Notes); });
		AddButton(LOCTEXT("HowToBtn2", "Как играть"), [this]() { ShowPage(HowTo); });
		AddButton(LOCTEXT("SettingsBtn2", "Настройки"), [this]() { ShowPage(Settings); });
		AddButton(LOCTEXT("Leave", "В главное меню"), [PC]() { if (PC.IsValid()) PC->LeaveToMenu(); });
		AddButton(LOCTEXT("QuitGame", "Выйти из игры"), [PC]() { if (PC.IsValid()) PC->QuitGame(); });
	}

	ChildSlot
	[
		SNew(SOverlay)
		// Затемнение: слева гуще, чтобы читался текст
		+ SOverlay::Slot()
		[
			SNew(SBorder).BorderImage(White()).BorderBackgroundColor(FLinearColor(0.f, 0.f, 0.f, bMainMenu ? 0.6f : 0.72f))
		]
		+ SOverlay::Slot().Padding(FMargin(80.f, 60.f, 60.f, 50.f))
		[
			SNew(SHorizontalBox)
			// Левая колонка: название и кнопки
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(STextBlock)
					.Text(bMainMenu ? LOCTEXT("Title", "ЧЁРНЫЙ ПЕРЕВАЛ") : LOCTEXT("Paused", "ПАУЗА"))
					.Font(Font(bMainMenu ? 54 : 44, true))
					.ColorAndOpacity(bMainMenu ? BloodColor : TextColor)
					.ShadowOffset(FVector2D(2.f, 2.f))
					.ShadowColorAndOpacity(FLinearColor(0.f, 0.f, 0.f, 0.8f))
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 2.f, 0.f, 26.f)
				[
					SNew(SBox).WidthOverride(400.f)
					[
						MakeText(bMainMenu ? LOCTEXT("Tagline", "Кооперативный хоррор на 2–4 игрока.\nДед ждёт вас в хижине. Или не дед.")
							: LOCTEXT("PauseTagline", "Игра не останавливается — друзья всё ещё в лесу."), 15, DimColor)
					]
				]
				+ SVerticalBox::Slot().AutoHeight()[Buttons]
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(50.f, 0.f)
			[
				SNew(SBox).WidthOverride(2.f)
				[
					SNew(SBorder).BorderImage(White()).BorderBackgroundColor(FLinearColor(0.6f, 0.08f, 0.06f, 0.5f))
				]
			]
			// Правая колонка: страница
			+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
			[
				SNew(SBox).MaxDesiredWidth(640.f).MaxDesiredHeight(760.f)
				[
					SAssignNew(Pages, SWidgetSwitcher)
					+ SWidgetSwitcher::Slot()[MakeHomePage(InArgs._Message)]
					+ SWidgetSwitcher::Slot()[MakeJoinPage()]
					+ SWidgetSwitcher::Slot()[MakeHowToPage()]
					+ SWidgetSwitcher::Slot()[MakeSettingsPage()]
					+ SWidgetSwitcher::Slot()[MakeNotesPage()]
				]
			]
		]
	];
}

TSharedRef<SWidget> SHorrorMenu::MakeHomePage(const FString& Message)
{
	TSharedRef<SVerticalBox> Box = SNew(SVerticalBox);
	if (bMainMenu)
	{
		Box->AddSlot().AutoHeight()[MakeText(LOCTEXT("StoryHead", "Зима. Перевал завалило снегом."), 22, TextColor, true)];
		Box->AddSlot().AutoHeight().Padding(0.f, 10.f, 0.f, 0.f)
		[
			MakeText(LOCTEXT("StoryBody",
				"Дед Семён позвал внуков по рации в свою хижину за посёлком Чёрный Перевал. "
				"Посёлок пуст. На снегу следы, которые начинаются босыми ногами и кончаются копытами.\n\n"
				"В лесу живёт тот, кто носит шкуры: он надевает облик забранных — людей и зверей — "
				"и говорит их голосами. Если стадо бежит, не подходите к тому, кто остался.\n\n"
				"V — микрофон. B — подражание. При включённом подражании игра делится короткими фразами с участниками матча."), 16, DimColor)
		];
		if (!Message.IsEmpty())
		{
			Box->AddSlot().AutoHeight().Padding(0.f, 20.f, 0.f, 0.f)[MakeText(FText::FromString(Message), 16, BloodColor, true)];
		}
		Box->AddSlot().AutoHeight().Padding(0.f, 24.f, 0.f, 0.f)
		[
			MakeText(FText::Format(LOCTEXT("HostHelp", "Хост жмёт «Создать игру», друзья — «Подключиться» и вводят его IP.\nТвой IP в локальной сети: {0}"),
				FText::FromString(GetLocalIp())), 14, DimColor)
		];
	}
	else
	{
		const AHorrorGameState* Story = Owner.IsValid() && Owner->GetWorld() ? Owner->GetWorld()->GetGameState<AHorrorGameState>() : nullptr;
		if (Story)
		{
			Box->AddSlot().AutoHeight()[MakeText(FText::FromString(AHorrorGameState::GetChapterTitle(Story->Stage)), 26, BloodColor, true)];
			Box->AddSlot().AutoHeight().Padding(0.f, 10.f, 0.f, 0.f)[MakeText(FText::FromString(Story->GetObjective()), 19, TextColor)];
			const FString Detail = Story->GetObjectiveDetail();
			if (!Detail.IsEmpty())
			{
				Box->AddSlot().AutoHeight().Padding(0.f, 6.f, 0.f, 0.f)[MakeText(FText::FromString(Detail), 15, DimColor)];
			}
		}
		if (Owner.IsValid() && Owner->GetNetMode() == NM_ListenServer)
		{
			UNetDriver* Driver = Owner->GetWorld()->GetNetDriver();
			const TSharedPtr<const FInternetAddr> Addr = Driver ? Driver->GetLocalAddr() : nullptr;
			const int32 Port = Addr.IsValid() ? Addr->GetPort() : Owner->GetWorld()->URL.Port;
			Box->AddSlot().AutoHeight().Padding(0.f, 26.f, 0.f, 0.f)
			[
				MakeText(FText::Format(LOCTEXT("HostIp", "Адрес для друзей в локальной сети   {0}"),
					FText::FromString(FString::Printf(TEXT("%s:%d"), *GetLocalIp(), Port))), 14, DimColor)
			];
		}
	}
	return Box;
}

TSharedRef<SWidget> SHorrorMenu::MakeJoinPage()
{
	TWeakObjectPtr<AHorrorPlayerController> PC = Owner;
	TSharedRef<SVerticalBox> Box = SNew(SVerticalBox);
	Box->AddSlot().AutoHeight()[MakeText(LOCTEXT("JoinHead", "Подключиться к другу"), 24, TextColor, true)];
	Box->AddSlot().AutoHeight().Padding(0.f, 16.f, 0.f, 4.f)[MakeText(LOCTEXT("IpLabel", "IP хоста:"), 15, DimColor)];
	Box->AddSlot().AutoHeight()
	[
		SNew(SBox).WidthOverride(380.f).HeightOverride(46.f).HAlign(HAlign_Left)
		[
			SNew(SBox).WidthOverride(380.f)
			[
				SAssignNew(IpBox, SEditableTextBox)
				.Text(FText::FromString(AHorrorPlayerController::LoadLastIp()))
				.HintText(LOCTEXT("IpHint", "например 192.168.1.5"))
				.Font(Font(20))
				.OnTextCommitted_Lambda([PC](const FText& Text, ETextCommit::Type Commit)
				{
					if (Commit == ETextCommit::OnEnter && PC.IsValid())
					{
						PC->JoinGame(Text.ToString());
					}
				})
			]
		]
	];
	TSharedPtr<SEditableTextBox> Ip = IpBox;
	Box->AddSlot().AutoHeight().Padding(0.f, 12.f, 0.f, 0.f).HAlign(HAlign_Left)
	[
		MakeButton(LOCTEXT("Join", "Подключиться"), [PC, Ip]()
		{
			if (PC.IsValid() && Ip.IsValid())
			{
				PC->JoinGame(Ip->GetText().ToString());
			}
		}, true)
	];
	Box->AddSlot().AutoHeight().Padding(0.f, 8.f, 0.f, 0.f).HAlign(HAlign_Left)
	[
		MakeButton(LOCTEXT("JoinMonster", "Подключиться за скинволкера"), [PC, Ip]()
		{
			if (PC.IsValid() && Ip.IsValid())
			{
				PC->JoinGame(Ip->GetText().ToString(), true);
			}
		})
	];
	Box->AddSlot().AutoHeight().Padding(0.f, 18.f, 0.f, 0.f)
	[
		MakeText(LOCTEXT("JoinHelp",
			"В одной сети (Wi-Fi, LAN) — просто IP хоста.\n"
			"Через интернет — общая сеть Radmin VPN / ZeroTier или проброс порта 7777 (UDP) у хоста."), 14, DimColor)
	];
	return Box;
}

TSharedRef<SWidget> SHorrorMenu::MakeHowToPage()
{
	return SNew(SScrollBox)
	+ SScrollBox::Slot()
	[
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()[MakeText(LOCTEXT("HowHead", "Как выжить"), 24, TextColor, true)]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 10.f, 0.f, 0.f)
		[
			MakeText(LOCTEXT("HowBody",
				"• Держитесь вместе. Оно нападает на тех, кто отбился от группы.\n"
				"• Если товарища схватили — догоните и жмите E: вдвоём его можно отбить.\n"
				"• Оно надевает облик забранных. Подойди и нажми E — «проверить» товарища. Только не один на один.\n"
				"• Зверь, который не убегает от человека, — не зверь. Олени и зайцы боятся вас. Тот, кто стоит и смотрит, — нет.\n"
				"• Голоса из леса — это не ваши друзья. И не дед.\n"
				"• Холод: грейтесь у бочек с огнём в посёлке и у печи в хижине. Одиночество и мороз сводят с ума.\n"
				"• Огонь — единственное, чего оно боится. Пока горит печь, в хижине безопасно. Носите дрова из поленницы.\n"
				"• Факел из печи защищает того, кто его несёт.\n"
				"• У каждого охотничий карабин: 5 патронов в магазине. Пуля ранит и прогоняет чудовище, срывает с него чужую шкуру "
				"и заставляет бросить добычу — но убить его можно только огнём. Патроны — в ящиках охотников с зелёным огоньком.\n"
				"• Осторожно: выстрел по товарищу сбивает его с ног. А выстрел по «товарищу», который не упал…"), 15, DimColor)
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 22.f, 0.f, 0.f)[MakeText(LOCTEXT("KeysHead", "Управление"), 20, TextColor, true)]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 8.f, 0.f, 0.f)
		[
			MakeText(LOCTEXT("KeysBody",
				"WASD — идти     Shift — бег     Пробел — прыжок\n"
				"F — фонарик     E — действие (держать — для долгих действий)\n"
				"Esc — пауза     Голос включён всегда: тебя слышат те, кто рядом.\n"
				"ЛКМ — выстрел     ПКМ — оптика     R — перезарядка\n"
				"В машине: W/S — газ и тормоз, A/D — руль, E — выйти."), 15, DimColor)
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 22.f, 0.f, 0.f)[MakeText(LOCTEXT("MonsterHead", "Игра за скинволкера"), 20, TextColor, true)]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 8.f, 0.f, 0.f)
		[
			MakeText(LOCTEXT("MonsterBody",
				"Один игрок может стать чудовищем: «Создать игру за скинволкера» или «Подключиться за скинволкера».\n"
				"Цель — забрать всех. Ты чуешь людей сквозь лес: отбившиеся от группы отмечены красным.\n"
				"ЛКМ — удар лапой (сбивает с ног) или схватить отбившегося     Пробел — прыжок\n"
				"F — обернуться зверем     G — надеть облик забранного     Q — заговорить чужим голосом     R — вой\n"
				"Утащи жертву подальше от остальных — и она твоя. Огня боишься, пули ранят и сбивают с ног."), 15, DimColor)
		]
	];
}

TSharedRef<SWidget> SHorrorMenu::MakeSlider(const FText& Label, TFunction<float()> Get, TFunction<void(float)> Set,
	float Min, float Max, TFunction<FText(float)> Format)
{
	return SNew(SHorizontalBox)
	+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
	[
		SNew(SBox).WidthOverride(230.f)[MakeText(Label, 16, TextColor)]
	]
	+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
	[
		SNew(SBox).WidthOverride(260.f)
		[
			SNew(SSlider)
			.Value_Lambda([Get, Min, Max]() { return (Get() - Min) / (Max - Min); })
			.SliderBarColor(FLinearColor(0.3f, 0.3f, 0.33f))
			.SliderHandleColor(BloodColor)
			.OnValueChanged_Lambda([this, Set, Min, Max](float V)
			{
				Set(FMath::Lerp(Min, Max, V));
				OnSettingsChanged();
			})
		]
	]
	+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(14.f, 0.f)
	[
		SNew(STextBlock).Font(Font(15)).ColorAndOpacity(DimColor)
		.Text_Lambda([Get, Format]() { return Format(Get()); })
	];
}

void SHorrorMenu::OnSettingsChanged()
{
	FHorrorSettings& S = FHorrorSettings::Get();
	S.Save();
	if (Owner.IsValid())
	{
		if (AHorrorCharacter* Character = Cast<AHorrorCharacter>(Owner->GetPawn()))
		{
			Character->ApplySettings();
		}
		S.ApplyAudio(Owner.Get());
	}
}

TSharedRef<SWidget> SHorrorMenu::MakeSettingsPage()
{
	FHorrorSettings* S = &FHorrorSettings::Get();
	auto Percent = [](float V) { return FText::FromString(FString::Printf(TEXT("%d%%"), FMath::RoundToInt(V * 100.f))); };
	return SNew(SVerticalBox)
	+ SVerticalBox::Slot().AutoHeight()[MakeText(LOCTEXT("SetHead", "Настройки"), 24, TextColor, true)]
	+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 18.f, 0.f, 0.f)
	[
		MakeSlider(LOCTEXT("Sens", "Чувствительность мыши"), [S]() { return S->Sensitivity; }, [S](float V) { S->Sensitivity = V; },
			0.2f, 3.f, [](float V) { return FText::FromString(FString::Printf(TEXT("%.2f"), V)); })
	]
	+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 12.f, 0.f, 0.f)
	[
		MakeSlider(LOCTEXT("Fov", "Поле зрения"), [S]() { return S->FieldOfView; }, [S](float V) { S->FieldOfView = FMath::RoundToFloat(V); },
			65.f, 100.f, [](float V) { return FText::FromString(FString::Printf(TEXT("%d°"), FMath::RoundToInt(V))); })
	]
	+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 12.f, 0.f, 0.f)
	[
		MakeSlider(LOCTEXT("Bright", "Яркость"), [S]() { return S->Brightness; }, [S](float V) { S->Brightness = V; },
			-1.f, 2.f, [](float V) { return FText::FromString(FString::Printf(TEXT("%+.1f"), V)); })
	]
	+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 12.f, 0.f, 0.f)
	[
		MakeSlider(LOCTEXT("Vol", "Громкость"), [S]() { return S->MasterVolume; }, [S](float V) { S->MasterVolume = V; },
			0.f, 1.f, Percent)
	]
	+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 16.f, 0.f, 0.f)
	[
		SNew(SCheckBox)
		.IsChecked_Lambda([S]() { return S->bInvertY ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
		.OnCheckStateChanged_Lambda([this, S](ECheckBoxState State)
		{
			S->bInvertY = State == ECheckBoxState::Checked;
			OnSettingsChanged();
		})
		[
			MakeText(LOCTEXT("Invert", "  Инвертировать мышь по вертикали"), 16, TextColor)
		]
	]
	+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 22.f, 0.f, 0.f)
	[
		MakeText(LOCTEXT("SetHint", "Ночь задумана тёмной. Если не видно совсем ничего — прибавьте яркость, но фонарик выключать не советуем."), 14, DimColor)
	];
}

TSharedRef<SWidget> SHorrorMenu::MakeNotesPage()
{
	TSharedRef<SVerticalBox> Box = SNew(SVerticalBox);
	Box->AddSlot().AutoHeight()[MakeText(LOCTEXT("NotesHead", "Записки и дневник"), 24, TextColor, true)];
	const AHorrorGameState* Story = Owner.IsValid() && Owner->GetWorld() ? Owner->GetWorld()->GetGameState<AHorrorGameState>() : nullptr;
	bool bAny = false;
	if (Story)
	{
		for (int32 i = 0; i < StoryText::NumNotes(); ++i)
		{
			if (Story->NotesMask & (1 << i))
			{
				bAny = true;
				Box->AddSlot().AutoHeight().Padding(0.f, 16.f, 0.f, 0.f)[MakeText(FText::FromString(StoryText::NoteTitle(i)), 18, BloodColor, true)];
				Box->AddSlot().AutoHeight().Padding(0.f, 4.f, 0.f, 0.f)[MakeText(FText::FromString(StoryText::NoteBody(i)), 14, DimColor)];
			}
		}
		if (Story->bJournalRead)
		{
			bAny = true;
			Box->AddSlot().AutoHeight().Padding(0.f, 16.f, 0.f, 0.f)[MakeText(FText::FromString(StoryText::JournalTitle()), 18, BloodColor, true)];
			Box->AddSlot().AutoHeight().Padding(0.f, 4.f, 0.f, 0.f)[MakeText(FText::FromString(StoryText::JournalBody()), 14, DimColor)];
		}
	}
	if (!bAny)
	{
		Box->AddSlot().AutoHeight().Padding(0.f, 12.f, 0.f, 0.f)
		[
			MakeText(LOCTEXT("NoNotes", "Пока ничего. Записки деда ждут у домов посёлка — у них горят свечи."), 15, DimColor)
		];
	}
	return SNew(SScrollBox) + SScrollBox::Slot()[Box];
}

FReply SHorrorMenu::OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent)
{
	if (InKeyEvent.GetKey() == EKeys::Escape)
	{
		if (CurrentPage != Home)
		{
			ShowPage(Home); // сначала — назад к первой странице
			return FReply::Handled();
		}
		if (!bMainMenu && Owner.IsValid())
		{
			Owner->HideMenu();
			return FReply::Handled();
		}
	}
	return SCompoundWidget::OnKeyDown(MyGeometry, InKeyEvent);
}

// ================================================================ записка на экране

void SHorrorReadable::Construct(const FArguments& InArgs)
{
	SetVisibility(EVisibility::HitTestInvisible);
	ChildSlot
	.HAlign(HAlign_Center)
	.VAlign(VAlign_Center)
	[
		SNew(SBox).WidthOverride(640.f).MaxDesiredHeight(820.f)
		[
			SNew(SBorder)
			.BorderImage(White())
			.BorderBackgroundColor(PaperColor)
			.Padding(FMargin(44.f, 36.f))
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(STextBlock).Text(FText::FromString(InArgs._Title)).Font(Font(22, true))
					.ColorAndOpacity(FLinearColor(0.35f, 0.05f, 0.03f)).AutoWrapText(true)
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 6.f, 0.f, 14.f)
				[
					SNew(SBox).HeightOverride(2.f)
					[
						SNew(SBorder).BorderImage(White()).BorderBackgroundColor(FLinearColor(0.35f, 0.25f, 0.18f, 0.6f))
					]
				]
				+ SVerticalBox::Slot().FillHeight(1.f)
				[
					SNew(STextBlock).Text(FText::FromString(InArgs._Body)).Font(Font(16))
					.ColorAndOpacity(InkColor).AutoWrapText(true).LineHeightPercentage(1.1f)
				]
				+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Right).Padding(0.f, 18.f, 0.f, 0.f)
				[
					SNew(STextBlock).Text(LOCTEXT("CloseNote", "E / Esc — закрыть")).Font(Font(13))
					.ColorAndOpacity(FLinearColor(0.35f, 0.3f, 0.25f))
				]
			]
		]
	];
}

#undef LOCTEXT_NAMESPACE
