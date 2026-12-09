#include "DirectorGameMode.h"
#include "DirectorHUD.h"
#include "GameFramework/SpectatorPawn.h"
#include "GameFramework/PlayerController.h"

ADirectorGameMode::ADirectorGameMode()
{
	// The human only watches: no character of their own.
	DefaultPawnClass = ASpectatorPawn::StaticClass();
	PlayerControllerClass = APlayerController::StaticClass();

	// On-screen Director panel and live intensity graph.
	HUDClass = ADirectorHUD::StaticClass();
}