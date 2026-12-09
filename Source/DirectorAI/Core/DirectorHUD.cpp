#include "DirectorHUD.h"
#include "../Director/DirectorManager.h"
#include "SurvivorCharacter.h"
#include "SurvivorAIController.h"
#include "ExperimentRunner.h"
#include "Kismet/KismetSystemLibrary.h"
#include "EngineUtils.h"
#include "InputCoreTypes.h"
#include "GameFramework/PlayerController.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/Font.h"
#include "Engine/World.h"

ADirectorHUD::ADirectorHUD()
{
}

void ADirectorHUD::BeginPlay()
{
	Super::BeginPlay();

	if (GEngine)
	{
		bPreviousDebugMessages = GEngine->bEnableOnScreenDebugMessages;
		if (bHideEngineDebugMessages)
		{
			GEngine->bEnableOnScreenDebugMessages = false;   // the HUD replaces the debug text
		}
	}
}

void ADirectorHUD::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (GEngine)
	{
		GEngine->bEnableOnScreenDebugMessages = bPreviousDebugMessages;
	}
	Super::EndPlay(EndPlayReason);
}

ADirectorManager* ADirectorHUD::FindManager()
{
	if (CachedManager.IsValid())
	{
		return CachedManager.Get();
	}

	for (TActorIterator<ADirectorManager> It(GetWorld()); It; ++It)
	{
		CachedManager = *It;
		return *It;
	}
	return nullptr;
}

void ADirectorHUD::HandleToggleKeys()
{
	if (!PlayerOwner)
	{
		return;
	}
	if (PlayerOwner->WasInputKeyJustPressed(EKeys::H))
	{
		bShowPanel = !bShowPanel;
	}
	if (PlayerOwner->WasInputKeyJustPressed(EKeys::G))
	{
		bShowGraph = !bShowGraph;
	}
	if (PlayerOwner->WasInputKeyJustPressed(EKeys::Escape))
	{
		UKismetSystemLibrary::QuitGame(this, PlayerOwner, EQuitPreference::Quit, false);   // Esc closes the packaged game
	}
}

void ADirectorHUD::ResetHistory()
{
	Samples.Reset();
	Markers.Reset();
	LastSampleWorldTime = -1000.f;
	SumAbsError = 0.0;
	ErrorSampleCount = 0;
	InBandCount = 0;
	LastSeenDecisionCount = 0;
}

void ADirectorHUD::DrawHUD()
{
	Super::DrawHUD();

	if (!Canvas)
	{
		return;
	}

	HandleToggleKeys();

	UFont* Font = GEngine ? GEngine->GetSmallFont() : nullptr;
	const float Margin = 12.f;

	ADirectorManager* Manager = FindManager();
	if (!Manager)
	{
		DrawText(TEXT("No DirectorManager in the level"), FLinearColor::Red, Margin, Margin, Font, TextScale);
		return;
	}

	RecordSamples(Manager);

	// HUD column on the left of the screen.
	const float ColumnWidth = FMath::Max(280.f, Canvas->ClipX * PanelWidthFraction) - 2.f * Margin;
	float Y = Margin;

	if (bShowPanel)
	{
		Y = DrawInfoPanel(Manager, Margin, Margin, ColumnWidth) + 12.f;
	}

	if (bShowGraph)
	{
		const float GraphBottom = Canvas->ClipY - 28.f;
		// Leave room for the 3 legend lines above the graph; cap the graph height so it stays compact.
		const float GraphTop = FMath::Max(Y + 54.f, GraphBottom - 260.f);
		if (GraphBottom - GraphTop > 80.f)
		{
			DrawGraph(Manager, Margin, GraphTop, ColumnWidth, GraphBottom);
		}
	}

	DrawText(TEXT("H: panel   G: graph"), FLinearColor(0.6f, 0.6f, 0.6f), Margin, Canvas->ClipY - 20.f, Font, 0.9f);
}

//Data

void ADirectorHUD::RecordSamples(ADirectorManager* Manager)
{
	const float TrialTime = Manager->GetTrialTime();

	// A new trial started (clock went backwards or decisions were reset): clear the history.
	if (TrialTime + 0.5f < LastTrialTime || Manager->GetDecisionCount() < LastSeenDecisionCount)
	{
		ResetHistory();
	}
	LastTrialTime = TrialTime;

	// Action markers: each new decision that actually did something.
	if (Manager->GetDecisionCount() != LastSeenDecisionCount)
	{
		LastSeenDecisionCount = Manager->GetDecisionCount();
		if (Manager->GetLastAction() != EDirectorAction::None)
		{
			Markers.Add({ TrialTime, Manager->GetLastAction() });
		}
	}

	// Graph samples at a fixed game-time interval.
	const float Now = GetWorld()->GetTimeSeconds();
	if (Now - LastSampleWorldTime >= SampleInterval)
	{
		LastSampleWorldTime = Now;

		const float Intensity = Manager->GetIntensity();
		const float Target = Manager->GetTargetIntensity();
		Samples.Add({ TrialTime, Intensity, Target, Manager->GetPacingPhase() });

		// Running tracking scores (same idea as the experiment metrics).
		const float AbsError = FMath::Abs(Target - Intensity);
		SumAbsError += AbsError;
		++ErrorSampleCount;
		if (AbsError <= InBandTolerance)
		{
			++InBandCount;
		}
	}

	// Drop history that has scrolled off the graph.
	const float OldestTime = TrialTime - GraphWindowSeconds - 1.f;
	int32 RemoveCount = 0;
	while (RemoveCount < Samples.Num() && Samples[RemoveCount].Time < OldestTime) { ++RemoveCount; }
	if (RemoveCount > 0) { Samples.RemoveAt(0, RemoveCount); }

	RemoveCount = 0;
	while (RemoveCount < Markers.Num() && Markers[RemoveCount].Time < OldestTime) { ++RemoveCount; }
	if (RemoveCount > 0) { Markers.RemoveAt(0, RemoveCount); }
}

//Info panel

float ADirectorHUD::DrawInfoPanel(ADirectorManager* Manager, float Left, float Top, float Width)
{
	struct FLine
	{
		FString Text;
		FLinearColor Colour;
	};
	TArray<FLine> Lines;

	const FLinearColor White(1.f, 1.f, 1.f);
	const FLinearColor Grey(0.75f, 0.75f, 0.75f);
	const FLinearColor Yellow(1.f, 0.85f, 0.2f);
	const FLinearColor Pink(1.f, 0.5f, 1.f);
	const FLinearColor Cyan(0.3f, 0.9f, 1.f);
	const FLinearColor Green(0.4f, 1.f, 0.4f);

	// Director
	const UDirectorPolicyComponent* Policy = Manager->GetActivePolicy();
	Lines.Add({ FString::Printf(TEXT("AI DIRECTOR   [%s]"), Policy ? *Policy->GetPolicyName() : TEXT("Off")), White });
	// Experiment progress (if an experiment is running)
	for (TActorIterator<AExperimentRunner> It(GetWorld()); It; ++It)
	{
		const FString Status = It->GetStatusText();
		if (!Status.IsEmpty())
		{
			Lines.Add({ Status, FLinearColor(0.3f, 1.f, 0.6f) });
		}
		break;
	}

	FLinearColor PhaseText = PhaseColour(Manager->GetPacingPhase());
	PhaseText.A = 1.f;
	Lines.Add({ FString::Printf(TEXT("Phase: %s      t = %.0f s"),
		*UEnum::GetDisplayValueAsText(Manager->GetPacingPhase()).ToString(), Manager->GetTrialTime()), PhaseText });

	Lines.Add({ FString::Printf(TEXT("Intensity %.1f    Target %.1f    Error %+.1f"),
		Manager->GetIntensity(), Manager->GetTargetIntensity(), Manager->GetIntensityError()), Yellow });

	const float MeanAbsError = ErrorSampleCount > 0 ? float(SumAbsError / ErrorSampleCount) : 0.f;
	const float InBandPercent = ErrorSampleCount > 0 ? 100.f * InBandCount / ErrorSampleCount : 0.f;
	Lines.Add({ FString::Printf(TEXT("Mean |error| %.1f     on target (+/-%.0f): %.0f%%"),
		MeanAbsError, InBandTolerance, InBandPercent), Yellow });

	// Last action
	FString LastActionText = TEXT("none yet");
	if (Markers.Num() > 0)
	{
		const FActionMarker& Last = Markers.Last();
		LastActionText = FString::Printf(TEXT("%s (%.0f s ago)"),
			*UEnum::GetDisplayValueAsText(Last.Action).ToString(), Manager->GetTrialTime() - Last.Time);
	}
	Lines.Add({ FString::Printf(TEXT("Last action: %s"), *LastActionText), White });

	// Why: the decision path, one step per line
	Lines.Add({ TEXT("Why (latest decision):"), Pink });
	TArray<FString> Steps;
	Manager->GetLastExplanation().ParseIntoArray(Steps, TEXT(" -> "), true);
	for (int32 Index = 0; Index < Steps.Num(); ++Index)
	{
		const bool bIsResult = (Index == Steps.Num() - 1) && Steps.Num() > 1;
		const FString Prefix = bIsResult ? TEXT("   => ") : TEXT("   ");
		Lines.Add({ Prefix + Steps[Index], Pink });
	}

	// Arena and cost
	Lines.Add({ FString::Printf(TEXT("Enemies %d    Pickups %d    Decisions %d (%.1f us avg)"),
		Manager->GetAliveEnemyCount(), Manager->GetAlivePickupCount(), Manager->GetDecisionCount(), Manager->GetAverageDecisionMicroseconds()), Grey });

	const FDirectorSpawnStats& Spawn = Manager->GetSpawnStats();
	Lines.Add({ FString::Printf(TEXT("Spawned   G %d   H %d   S %d   + %d   A %d    (in sight %d)"),
		Spawn.SmallGroups, Spawn.Hordes, Spawn.Specials, Spawn.HealthDrops, Spawn.AmmoDrops, Spawn.SpawnsInSight), Grey });

	// Bot
	if (const ASurvivorCharacter* Survivor = Manager->GetSurvivor())
	{
		const ASurvivorAIController* Bot = Cast<ASurvivorAIController>(Survivor->GetController());
		Lines.Add({ FString::Printf(TEXT("BOT   skill %.2f    %s"),
			Bot ? Bot->GetSkill() : Survivor->GetBotSkill(),
			Bot ? *UEnum::GetDisplayValueAsText(Bot->GetBotState()).ToString() : TEXT("(player controlled)")), Green });

		const FSurvivorStats& Stats = Survivor->GetStats();
		Lines.Add({ FString::Printf(TEXT("HP %.0f    Ammo %d    Medkits %d    Pickups %d"),
			Survivor->GetHealth(), Survivor->GetAmmo(), Survivor->GetMedkits(), Stats.PickupsCollected), Cyan });

		const float Accuracy = Stats.ShotsFired > 0 ? 100.f * Stats.ShotsHit / Stats.ShotsFired : 0.f;
		Lines.Add({ FString::Printf(TEXT("Kills %d    Deaths %d    Accuracy %.0f%%"),
			Stats.Kills, Stats.Deaths, Accuracy), Cyan });
	}
	else
	{
		Lines.Add({ TEXT("No survivor found"), FLinearColor::Red });
	}

	// Background sized to the content, then the text
	const float Height = Lines.Num() * LineHeight() + 12.f;
	DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.65f), Left, Top, Width, Height);

	UFont* Font = GEngine ? GEngine->GetSmallFont() : nullptr;
	float Y = Top + 6.f;
	for (const FLine& Line : Lines)
	{
		DrawText(Line.Text, Line.Colour, Left + 8.f, Y, Font, TextScale);
		Y += LineHeight();
	}

	return Top + Height;
}

//Graph

void ADirectorHUD::DrawGraph(ADirectorManager* Manager, float Left, float Top, float Width, float Bottom)
{
	UFont* Font = GEngine ? GEngine->GetSmallFont() : nullptr;

	const float AxisLabelWidth = 34.f;
	const float GraphLeft = Left + AxisLabelWidth;
	const float GraphWidth = Width - AxisLabelWidth;
	const float GraphTop = Top;
	const float GraphBottom = Bottom;
	const float GraphHeight = GraphBottom - GraphTop;

	const float Now = Manager->GetTrialTime();
	const float WindowStart = Now - GraphWindowSeconds;

	auto TimeToX = [&](float Time) { return GraphLeft + FMath::Clamp((Time - WindowStart) / GraphWindowSeconds, 0.f, 1.f) * GraphWidth; };
	auto ValueToY = [&](float Value) { return GraphBottom - FMath::Clamp(Value, 0.f, 100.f) / 100.f * GraphHeight; };

	// Legend (three short lines above the graph)
	DrawText(FString::Printf(TEXT("Intensity (yellow) vs target (white), last %.0f s"), GraphWindowSeconds),
		FLinearColor::White, Left, GraphTop - 52.f, Font, TextScale);

	float LegendX = Left;
	static const EPacingPhase Phases[] = { EPacingPhase::BuildUp, EPacingPhase::Peak, EPacingPhase::Fade, EPacingPhase::Relax };
	for (const EPacingPhase Phase : Phases)
	{
		FLinearColor Colour = PhaseColour(Phase);
		Colour.A = 0.9f;
		DrawRect(Colour, LegendX, GraphTop - 33.f, 11.f, 11.f);
		DrawText(UEnum::GetDisplayValueAsText(Phase).ToString(), FLinearColor(0.85f, 0.85f, 0.85f), LegendX + 15.f, GraphTop - 36.f, Font, 1.f);
		LegendX += 78.f;
	}
	DrawText(TEXT("G group   H horde   S special   + health   A ammo"), FLinearColor(0.85f, 0.85f, 0.85f), Left, GraphTop - 19.f, Font, 1.f);

	// Background
	DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.65f), GraphLeft, GraphTop, GraphWidth, GraphHeight);

	// Phase bands (consecutive samples of the same phase merged into one rectangle)
	if (Samples.Num() > 0)
	{
		int32 BandStart = 0;
		for (int32 Index = 1; Index <= Samples.Num(); ++Index)
		{
			if (Index == Samples.Num() || Samples[Index].Phase != Samples[BandStart].Phase)
			{
				const float X0 = TimeToX(Samples[BandStart].Time);
				const float X1 = TimeToX(Index < Samples.Num() ? Samples[Index].Time : Now);
				if (X1 > X0)
				{
					DrawRect(PhaseColour(Samples[BandStart].Phase), X0, GraphTop, X1 - X0, GraphHeight);
				}
				BandStart = Index;
			}
		}
	}

	// Grid lines and value labels
	static const float GridValues[] = { 0.f, 20.f, 50.f, 80.f, 100.f };
	for (const float Value : GridValues)
	{
		const float Y = ValueToY(Value);
		DrawLine(GraphLeft, Y, GraphLeft + GraphWidth, Y, FLinearColor(1.f, 1.f, 1.f, 0.15f), 1.f);
		DrawText(FString::Printf(TEXT("%.0f"), Value), FLinearColor(0.7f, 0.7f, 0.7f), Left, Y - 7.f, Font, 1.f);
	}

	// Action markers
	for (const FActionMarker& Marker : Markers)
	{
		if (Marker.Time < WindowStart)
		{
			continue;
		}
		const float X = TimeToX(Marker.Time);
		const FLinearColor Colour = ActionColour(Marker.Action);
		DrawLine(X, GraphTop, X, GraphBottom, FLinearColor(Colour.R, Colour.G, Colour.B, 0.6f), 2.f);
		DrawText(ActionShortLabel(Marker.Action), Colour, X + 2.f, GraphTop + 2.f, Font, 1.f);
	}

	// Target (white) and intensity (yellow) lines
	for (int32 Index = 1; Index < Samples.Num(); ++Index)
	{
		const FSample& A = Samples[Index - 1];
		const FSample& B = Samples[Index];
		if (A.Time < WindowStart)
		{
			continue;
		}
		DrawLine(TimeToX(A.Time), ValueToY(A.Target), TimeToX(B.Time), ValueToY(B.Target), FLinearColor(1.f, 1.f, 1.f, 0.9f), 2.f);
		DrawLine(TimeToX(A.Time), ValueToY(A.Intensity), TimeToX(B.Time), ValueToY(B.Intensity), FLinearColor(1.f, 0.85f, 0.1f), 3.f);
	}
}

//Colours and labels

FLinearColor ADirectorHUD::PhaseColour(EPacingPhase Phase)
{
	switch (Phase)
	{
	case EPacingPhase::BuildUp: return FLinearColor(0.95f, 0.55f, 0.1f, 0.22f);  // orange
	case EPacingPhase::Peak:    return FLinearColor(0.95f, 0.1f, 0.1f, 0.25f);   // red
	case EPacingPhase::Fade:    return FLinearColor(0.3f, 0.45f, 0.95f, 0.22f);  // blue
	case EPacingPhase::Relax:   return FLinearColor(0.15f, 0.8f, 0.35f, 0.22f);  // green
	default:                    return FLinearColor(0.5f, 0.5f, 0.5f, 0.2f);
	}
}

FLinearColor ADirectorHUD::ActionColour(EDirectorAction Action)
{
	switch (Action)
	{
	case EDirectorAction::SpawnSmallGroup: return FLinearColor(1.f, 0.55f, 0.45f);  // light red
	case EDirectorAction::SpawnHorde:      return FLinearColor(1.f, 0.15f, 0.15f);  // red
	case EDirectorAction::SpawnSpecial:    return FLinearColor(0.8f, 0.3f, 1.f);    // purple
	case EDirectorAction::DropHealth:      return FLinearColor(0.2f, 1.f, 0.3f);    // green
	case EDirectorAction::DropAmmo:        return FLinearColor(1.f, 0.8f, 0.1f);    // gold
	default:                               return FLinearColor::White;
	}
}

FString ADirectorHUD::ActionShortLabel(EDirectorAction Action)
{
	switch (Action)
	{
	case EDirectorAction::SpawnSmallGroup: return TEXT("G");
	case EDirectorAction::SpawnHorde:      return TEXT("H");
	case EDirectorAction::SpawnSpecial:    return TEXT("S");
	case EDirectorAction::DropHealth:      return TEXT("+");
	case EDirectorAction::DropAmmo:        return TEXT("A");
	default:                               return TEXT("");
	}
}