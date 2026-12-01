// Fill out your copyright notice in the Description page of Project Settings.

#include "DirectorGameMode.h"
#include "GameFramework/SpectatorPawn.h"
#include "GameFramework/PlayerController.h"

ADirectorGameMode::ADirectorGameMode()
{
	// The human only watches: no character of their own.
	DefaultPawnClass = ASpectatorPawn::StaticClass();
	PlayerControllerClass = APlayerController::StaticClass();
}