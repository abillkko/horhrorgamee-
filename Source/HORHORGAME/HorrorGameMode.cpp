#include "HorrorGameMode.h"

#include "HorrorCharacter.h"
#include "HorrorHUD.h"

AHorrorGameMode::AHorrorGameMode()
{
	DefaultPawnClass = AHorrorCharacter::StaticClass();
	HUDClass = AHorrorHUD::StaticClass();
}
