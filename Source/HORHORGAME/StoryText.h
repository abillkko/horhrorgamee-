#pragma once

#include "CoreMinimal.h"

/** Строчка, которую говорит персонаж (субтитр). */
struct FStoryLine
{
	const TCHAR* Speaker;
	const TCHAR* Text;
	float Duration;
};

/**
 * Все тексты сюжета «Чёрный Перевал» в одном месте: рация, записки, дневник, реплики.
 * Меняйте здесь — код трогать не нужно.
 */
namespace StoryText
{
	/** Цвета говорящих в субтитрах. */
	FLinearColor SpeakerColor(const FString& Speaker);

	/** Начало: дед зовёт по рации. */
	TArrayView<const FStoryLine> RadioIntro();

	/** Приехали в посёлок, мотор заглох. */
	TArrayView<const FStoryLine> TownArrival();

	/** Все записки найдены — дед зовёт в хижину. */
	TArrayView<const FStoryLine> NotesDone();

	/** Дошли до хижины. */
	TArrayView<const FStoryLine> CabinFound();

	/** Началась ночь. */
	TArrayView<const FStoryLine> NightStart();

	/** «Дед» стучится и зовёт (ночью, по рации). */
	TArrayView<const FStoryLine> FakeGrandpa();

	/** Рассвет близко — пора в логово. */
	TArrayView<const FStoryLine> LairStart();

	/** Победа и поражение. */
	TArrayView<const FStoryLine> Victory();
	TArrayView<const FStoryLine> Lost();

	/** Записки деда: заголовок, текст и одна строчка для остальных игроков. */
	int32 NumNotes();
	FString NoteTitle(int32 Index);
	FString NoteBody(int32 Index);
	FString NoteSummary(int32 Index);

	FString JournalTitle();
	FString JournalBody();

	/** Подсказки-реплики от системы. */
	extern const TCHAR* const FireLow;
	extern const TCHAR* const FireOut;
	extern const TCHAR* const FireBack;
	extern const TCHAR* const TorchTaken;
	extern const TCHAR* const TorchDropped;
	extern const TCHAR* const BurnStart;
	extern const TCHAR* const AnimalWarning;
}
