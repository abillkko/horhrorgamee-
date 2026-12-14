#include "StoryText.h"

namespace StoryText
{
	FLinearColor SpeakerColor(const FString& Speaker)
	{
		if (Speaker == TEXT("Рация")) return FLinearColor(0.55f, 0.85f, 0.55f);
		if (Speaker == TEXT("Дед Семён")) return FLinearColor(0.95f, 0.78f, 0.45f);
		if (Speaker == TEXT("???")) return FLinearColor(0.9f, 0.25f, 0.2f);
		if (Speaker.IsEmpty()) return FLinearColor(0.82f, 0.85f, 0.9f);
		return FLinearColor(0.8f, 0.85f, 0.95f);
	}

	static const FStoryLine GRadioIntro[] = {
		{ TEXT("Рация"), TEXT("...пш-ш-ш... внучата, слышите меня? Это дед Семён."), 5.f },
		{ TEXT("Рация"), TEXT("Дорогу за посёлком завалило, но до Чёрного Перевала вы проедете."), 5.5f },
		{ TEXT("Рация"), TEXT("Я жду вас в хижине, в лесу за посёлком. Записки оставил у домов."), 5.5f },
		{ TEXT("Рация"), TEXT("Только не останавливайтесь в лесу. И если кто-то позовёт из темноты — не отвечайте."), 6.5f },
	};

	static const FStoryLine GTownArrival[] = {
		{ TEXT(""), TEXT("Мотор чихнул и заглох. Стрелка бензина — на нуле."), 4.5f },
		{ TEXT(""), TEXT("В посёлке ни огонька. Только у трёх домов горят свечи."), 4.5f },
		{ TEXT("Рация"), TEXT("...пш-ш... записки... у домов... держитесь вместе..."), 4.5f },
	};

	static const FStoryLine GNotesDone[] = {
		{ TEXT(""), TEXT("Вдоль опушки зажглись фонари. Кто-то их зажёг — только что."), 5.f },
		{ TEXT("Рация"), TEXT("...идите по фонарям. Я затопил печь. Быстрее, пока не стемнело совсем."), 5.5f },
	};

	static const FStoryLine GCabinFound[] = {
		{ TEXT(""), TEXT("Хижина пуста. Печь холодная. Деда нет."), 4.5f },
		{ TEXT(""), TEXT("На столе — его дневник. Растопите печь, пока не замёрзли."), 5.f },
	};

	static const FStoryLine GNightStart[] = {
		{ TEXT(""), TEXT("Стемнело окончательно. Где-то совсем рядом хрустнула ветка."), 5.f },
		{ TEXT(""), TEXT("Огонь в печи — единственное, чего оно боится. Носите дрова из поленницы."), 6.f },
	};

	static const FStoryLine GFakeGrandpa[] = {
		{ TEXT("Рация"), TEXT("Внучата... это я, дед. Откройте... я замёрз..."), 5.f },
		{ TEXT("Рация"), TEXT("Почему вы не выходите? Выйдите ко мне. Один. Только один."), 5.5f },
		{ TEXT("Рация"), TEXT("...огонь... потушите огонь... мне больно смотреть..."), 5.f },
	};

	static const FStoryLine GLairStart[] = {
		{ TEXT(""), TEXT("Небо над перевалом начинает сереть. Оно ослабло перед рассветом."), 5.f },
		{ TEXT(""), TEXT("Возьмите огонь из печи и идите по костям на шестах — к логову. Сожгите первую шкуру."), 6.5f },
	};

	static const FStoryLine GVictory[] = {
		{ TEXT("???"), TEXT("А-А-А-А-А-А-А!"), 3.f },
		{ TEXT(""), TEXT("Шкура рассыпалась пеплом. Вой затих где-то в горах."), 5.f },
		{ TEXT(""), TEXT("Над Чёрным Перевалом встаёт солнце."), 5.f },
	};

	static const FStoryLine GLost[] = {
		{ TEXT("Рация"), TEXT("...внучата... приезжайте... я жду вас в хижине..."), 6.f },
	};

	TArrayView<const FStoryLine> RadioIntro() { return GRadioIntro; }
	TArrayView<const FStoryLine> TownArrival() { return GTownArrival; }
	TArrayView<const FStoryLine> NotesDone() { return GNotesDone; }
	TArrayView<const FStoryLine> CabinFound() { return GCabinFound; }
	TArrayView<const FStoryLine> NightStart() { return GNightStart; }
	TArrayView<const FStoryLine> FakeGrandpa() { return GFakeGrandpa; }
	TArrayView<const FStoryLine> LairStart() { return GLairStart; }
	TArrayView<const FStoryLine> Victory() { return GVictory; }
	TArrayView<const FStoryLine> Lost() { return GLost; }

	struct FNote
	{
		const TCHAR* Title;
		const TCHAR* Body;
		const TCHAR* Summary;
	};

	static const FNote GNotes[] = {
		{
			TEXT("Записка, приколотая к столбу"),
			TEXT("Внучата!\n\n")
			TEXT("Если читаете — значит, доехали. Посёлок опустел за одну неделю.\n\n")
			TEXT("Первой пропала Надя Ершова. Она говорила, что ночью её звала покойная мать — ")
			TEXT("тем самым голосом, из-за калитки. Надя вышла.\n\n")
			TEXT("Утром я нашёл её следы на снегу. Сначала босые ноги. Потом — копыта.\n\n")
			TEXT("Не выходите на голос. Даже если зовёт кто-то из вас.\n\n— дед Семён"),
			TEXT("Надя вышла на голос матери. Её следы превратились в копыта."),
		},
		{
			TEXT("Записка на двери сарая"),
			TEXT("Олени перестали бояться людей.\n\n")
			TEXT("Один стоял у колодца целый час и смотрел на окна Кузьминых. Не жевал, не моргал. ")
			TEXT("Когда я замахнулся палкой — он не убежал. Он улыбнулся.\n\n")
			TEXT("Ночью Кузьмин вышел к нему. Больше его никто не видел. ")
			TEXT("А через день он вернулся — и глаза у него светились в темноте, как у зверя.\n\n")
			TEXT("Запомните: настоящий зверь бежит от человека. Если зверь стоит и смотрит — уходите. Вдвоём.\n\n— С."),
			TEXT("Зверь, который не убегает от человека, — не зверь. Уходить только вдвоём."),
		},
		{
			TEXT("Записка под камнем у крыльца"),
			TEXT("Я ухожу в свою хижину, в лес за посёлком. Там печь и запас дров.\n\n")
			TEXT("Оно не любит огня. Пока печь горит — оно не войдёт. Я это проверил.\n\n")
			TEXT("Я зажгу фонари вдоль тропы — идите по ним. Не разбредайтесь, оно забирает тех, ")
			TEXT("кто остался один. Если кого-то схватят — отбивайте вдвоём, оно трусливо.\n\n")
			TEXT("Остальное — в дневнике, на столе в хижине.\n\n— дед"),
			TEXT("Дед ушёл в хижину. Идти по фонарям. Огонь в печи не пускает его внутрь."),
		},
	};

	int32 NumNotes() { return UE_ARRAY_COUNT(GNotes); }
	FString NoteTitle(int32 Index) { return GNotes[FMath::Clamp(Index, 0, NumNotes() - 1)].Title; }
	FString NoteBody(int32 Index) { return GNotes[FMath::Clamp(Index, 0, NumNotes() - 1)].Body; }
	FString NoteSummary(int32 Index) { return GNotes[FMath::Clamp(Index, 0, NumNotes() - 1)].Summary; }

	FString JournalTitle() { return TEXT("Дневник Семёна Ветрова"); }

	FString JournalBody()
	{
		return TEXT(
			"12 декабря. У колодца стоял олень. Смотрел на меня и улыбался. Я думал — показалось.\n\n"
			"16 декабря. Пропала Надя. Её мать умерла три года назад, а Надя слышала её голос.\n\n"
			"19 декабря. Старики называли это «тот, кто носит шкуры». Оно надевает кожу тех, кого забрало, — "
			"людей и зверей. Ходит их ногами, говорит их голосом. Но звериного страха у него нет: "
			"оно не бежит от человека. По этому его и узнаешь.\n\n"
			"21 декабря. Огонь. Оно не подходит к огню. Пока печь горит — в хижину ему не войти. "
			"Дрова — в поленнице у крыльца. Не давайте огню погаснуть до рассвета.\n\n"
			"23 декабря. Нашёл, где оно живёт. За хижиной, вверх по склону, — кости на шестах. "
			"Там висит первая шкура, его собственная. В ней вся его сила. "
			"Сжечь её надо огнём из этой печи, на рассвете, когда оно слабее всего.\n\n"
			"25 декабря. Оно украло мой голос. Я слышал себя из леса.\n\n"
			"Если меня позовут по рации — это не я.");
	}

	const TCHAR* const FireLow = TEXT("Огонь в печи догорает! Нужны дрова.");
	const TCHAR* const FireOut = TEXT("Огонь погас. Оно идёт.");
	const TCHAR* const FireBack = TEXT("Огонь снова горит.");
	const TCHAR* const TorchTaken = TEXT("взял факел. Идите по костям на шестах!");
	const TCHAR* const TorchDropped = TEXT("Факел потерян! Возьмите новый огонь из печи.");
	const TCHAR* const BurnStart = TEXT("Шкура занялась! Не отходи, держи огонь!");
	const TCHAR* const AnimalWarning = TEXT("Этот зверь не убегает...");
}
