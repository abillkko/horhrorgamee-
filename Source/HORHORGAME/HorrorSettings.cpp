#include "HorrorSettings.h"

#include "Engine/World.h"
#include "AudioDevice.h"
#include "Misc/ConfigCacheIni.h"

namespace
{
	const TCHAR* Section = TEXT("HorrorSettings");
}

FHorrorSettings& FHorrorSettings::Get()
{
	static FHorrorSettings Settings;
	static bool bLoaded = false;
	if (!bLoaded)
	{
		bLoaded = true;
		Settings.Load();
	}
	return Settings;
}

void FHorrorSettings::Load()
{
	if (!GConfig)
	{
		return;
	}
	GConfig->GetFloat(Section, TEXT("Sensitivity"), Sensitivity, GGameUserSettingsIni);
	GConfig->GetBool(Section, TEXT("InvertY"), bInvertY, GGameUserSettingsIni);
	GConfig->GetFloat(Section, TEXT("FieldOfView"), FieldOfView, GGameUserSettingsIni);
	GConfig->GetFloat(Section, TEXT("Brightness"), Brightness, GGameUserSettingsIni);
	GConfig->GetFloat(Section, TEXT("MasterVolume"), MasterVolume, GGameUserSettingsIni);
	Sensitivity = FMath::Clamp(Sensitivity, 0.2f, 3.f);
	FieldOfView = FMath::Clamp(FieldOfView, 65.f, 100.f);
	Brightness = FMath::Clamp(Brightness, -1.f, 2.f);
	MasterVolume = FMath::Clamp(MasterVolume, 0.f, 1.f);
}

void FHorrorSettings::Save() const
{
	if (!GConfig)
	{
		return;
	}
	GConfig->SetFloat(Section, TEXT("Sensitivity"), Sensitivity, GGameUserSettingsIni);
	GConfig->SetBool(Section, TEXT("InvertY"), bInvertY, GGameUserSettingsIni);
	GConfig->SetFloat(Section, TEXT("FieldOfView"), FieldOfView, GGameUserSettingsIni);
	GConfig->SetFloat(Section, TEXT("Brightness"), Brightness, GGameUserSettingsIni);
	GConfig->SetFloat(Section, TEXT("MasterVolume"), MasterVolume, GGameUserSettingsIni);
	GConfig->Flush(false, GGameUserSettingsIni);
}

void FHorrorSettings::ApplyAudio(const UObject* WorldContext) const
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	if (FAudioDeviceHandle Device = World ? World->GetAudioDevice() : FAudioDeviceHandle())
	{
		Device->SetTransientPrimaryVolume(MasterVolume);
	}
}
