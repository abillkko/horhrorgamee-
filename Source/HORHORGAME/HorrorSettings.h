#pragma once

#include "CoreMinimal.h"

/** Настройки игрока (мышь, поле зрения, яркость, громкость). Хранятся в GameUserSettings.ini [HorrorSettings]. */
struct FHorrorSettings
{
	float Sensitivity = 1.f;   // 0.2 .. 3
	bool bInvertY = false;
	float FieldOfView = 80.f;  // 65 .. 100
	float Brightness = 0.f;    // -1 .. 2 (компенсация экспозиции)
	float MasterVolume = 1.f;  // 0 .. 1

	static FHorrorSettings& Get();
	void Load();
	void Save() const;
	void ApplyAudio(const UObject* WorldContext) const;
};
