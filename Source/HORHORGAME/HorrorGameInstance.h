#pragma once

#include "CoreMinimal.h"
#include "Engine/GameInstance.h"
#include "HorrorGameInstance.generated.h"

/**
 * Живёт всю игру: помнит, почему оборвалась связь (показываем в меню),
 * и знает, когда карта — это фон для главного меню.
 */
UCLASS()
class HORHORGAME_API UHorrorGameInstance : public UGameInstance
{
	GENERATED_BODY()

public:
	virtual void Init() override;

	/** Главное меню: одиночный запуск без ?listen / подключения и не автотест. */
	static bool IsMenuWorld(const UWorld* World);

	/** Последняя ошибка сети (пусто — не было). Меню показывает и очищает. */
	FString ConsumeNetworkError();

	static const TCHAR* MapPath() { return TEXT("/Game/Maps/L_Mountain"); }

private:
	void OnNetworkFailure(UWorld* World, UNetDriver* NetDriver, ENetworkFailure::Type Type, const FString& Error);
	void OnTravelFailure(UWorld* World, ETravelFailure::Type Type, const FString& Error);

	FString LastNetworkError;
};
