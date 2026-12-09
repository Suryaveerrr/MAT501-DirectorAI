#include "ExperimentRunner.h"
#include "../Director/DirectorManager.h"
#include "SurvivorCharacter.h"
#include "SurvivorAIController.h"
#include "EnemyCharacter.h"
#include "Pickup.h"
#include "EngineUtils.h"
#include "TimerManager.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetSystemLibrary.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/DateTime.h"
#include "Engine/World.h"

AExperimentRunner::AExperimentRunner()
{
	PrimaryActorTick.bCanEverTick = false;

	Directors = { EDirectorType::DecisionTree, EDirectorType::FixedSchedule, EDirectorType::Random };
	Skills = { 0.f, 0.5f, 1.f };
}

void AExperimentRunner::BeginPlay()
{
	Super::BeginPlay();

	ApplyCommandLine();

	if (bRunOnStart)
	{
		// Give the level a moment to finish setting up (bot possession, navmesh) before the first trial.
		GetWorldTimerManager().SetTimer(StartTimer, this, &AExperimentRunner::StartExperiment, 1.f, false);
	}
}

void AExperimentRunner::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	GetWorldTimerManager().ClearTimer(StartTimer);
	GetWorldTimerManager().ClearTimer(LogTimer);
	GetWorldTimerManager().ClearTimer(EndTimer);

	if (bRunning)
	{
		WriteToFile(TEXT("config.txt"), FString::Printf(TEXT("Stopped early after %d of %d trials\n"), CurrentTrial, Plan.Num()), true);
	}
	Super::EndPlay(EndPlayReason);
}

//Configuration

FString AExperimentRunner::DirectorName(EDirectorType Type)
{
	switch (Type)
	{
	case EDirectorType::DecisionTree:  return TEXT("DecisionTree");
	case EDirectorType::FixedSchedule: return TEXT("Fixed");
	case EDirectorType::Random:        return TEXT("Random");
	default:                           return TEXT("Off");
	}
}

bool AExperimentRunner::ParseDirector(const FString& Text, EDirectorType& OutType)
{
	const FString Name = Text.TrimStartAndEnd().ToLower();
	if (Name == TEXT("dt") || Name == TEXT("tree") || Name == TEXT("decisiontree")) { OutType = EDirectorType::DecisionTree;  return true; }
	if (Name == TEXT("fixed") || Name == TEXT("fixedschedule")) { OutType = EDirectorType::FixedSchedule; return true; }
	if (Name == TEXT("random")) { OutType = EDirectorType::Random;        return true; }
	if (Name == TEXT("off")) { OutType = EDirectorType::Off;           return true; }
	return false;
}

void AExperimentRunner::ApplyCommandLine()
{
	const TCHAR* CommandLine = FCommandLine::Get();

	if (FParse::Param(CommandLine, TEXT("Experiment")))
	{
		bRunOnStart = true;
		bQuitWhenDone = true;   // command-line runs close themselves when finished
	}

	FParse::Value(CommandLine, TEXT("Trials="), TrialsPerCondition);
	FParse::Value(CommandLine, TEXT("Duration="), TrialDuration);
	FParse::Value(CommandLine, TEXT("Speed="), TimeDilation);
	FParse::Value(CommandLine, TEXT("Seed="), BaseSeed);
	FParse::Value(CommandLine, TEXT("ProximityWeight="), ProximityWeightOverride);
	FParse::Value(CommandLine, TEXT("DecayRate="), DecayRateOverride);

	FString Label;
	if (FParse::Value(CommandLine, TEXT("Label="), Label))
	{
		ExperimentLabel = Label;
	}

	FString DirectorList;
	if (FParse::Value(CommandLine, TEXT("Directors="), DirectorList, false))
	{
		TArray<FString> Parts;
		DirectorList.ParseIntoArray(Parts, TEXT(","), true);
		Directors.Reset();
		for (const FString& Part : Parts)
		{
			EDirectorType Type;
			if (ParseDirector(Part, Type))
			{
				Directors.Add(Type);
			}
		}
	}

	FString SkillList;
	if (FParse::Value(CommandLine, TEXT("Skills="), SkillList, false))
	{
		TArray<FString> Parts;
		SkillList.ParseIntoArray(Parts, TEXT(","), true);
		Skills.Reset();
		for (const FString& Part : Parts)
		{
			Skills.Add(FMath::Clamp(FCString::Atof(*Part), 0.f, 1.f));
		}
	}

	TrialsPerCondition = FMath::Max(1, TrialsPerCondition);
	TrialDuration = FMath::Max(10.f, TrialDuration);
	TimeDilation = FMath::Clamp(TimeDilation, 1.f, 20.f);
}

//Experiment flow 

void AExperimentRunner::StartExperiment()
{
	for (TActorIterator<ADirectorManager> It(GetWorld()); It; ++It) { Manager = *It; break; }
	for (TActorIterator<ASurvivorCharacter> It(GetWorld()); It; ++It) { Survivor = *It; break; }

	if (!Manager.IsValid() || !Survivor.IsValid())
	{
		UE_LOG(LogTemp, Error, TEXT("ExperimentRunner: needs a DirectorManager and a SurvivorCharacter in the level"));
		return;
	}

	// Plan: every Director x every skill x N trials. Trial k uses seed BaseSeed + k for every condition.
	Plan.Reset();
	for (const EDirectorType Director : Directors)
	{
		for (const float Skill : Skills)
		{
			for (int32 Trial = 0; Trial < TrialsPerCondition; ++Trial)
			{
				Plan.Add({ Director, Skill, Trial, BaseSeed + Trial });
			}
		}
	}
	if (Plan.Num() == 0)
	{
		UE_LOG(LogTemp, Error, TEXT("ExperimentRunner: no Directors or Skills to test"));
		return;
	}

	// Output folder: Saved/Experiments/<Label>_<date_time>
	const FString Stamp = FDateTime::Now().ToString(TEXT("%Y%m%d_%H%M%S"));
	OutputDir = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Experiments") / (ExperimentLabel + TEXT("_") + Stamp));
	IFileManager::Get().MakeDirectory(*OutputDir, true);

	// Settings, so every run is documented and reproducible.
	FString DirectorNames;
	for (const EDirectorType Director : Directors) { DirectorNames += DirectorName(Director) + TEXT(" "); }
	FString SkillValues;
	for (const float Skill : Skills) { SkillValues += FString::Printf(TEXT("%.2f "), Skill); }

	WriteToFile(TEXT("config.txt"), FString::Printf(
		TEXT("Label=%s\nDirectors=%s\nSkills=%s\nTrialsPerCondition=%d\nTotalTrials=%d\nTrialDuration=%.0f\nLogInterval=%.2f\nTimeDilation=%.1f\nBaseSeed=%d\nInBandTolerance=%.1f\nStarted=%s\n"),
		*ExperimentLabel, *DirectorNames, *SkillValues, TrialsPerCondition, Plan.Num(), TrialDuration, LogInterval,
		TimeDilation, BaseSeed, InBandTolerance, *FDateTime::Now().ToString()), false);

	WriteToFile(TEXT("summary.csv"),
		TEXT("Label,Director,Skill,Trial,Seed,Duration,Samples,MAE,RMSE,PercentInBand,MeanIntensity,MeanIntensityPeak,MeanIntensityRelax,")
		TEXT("Kills,Deaths,DamageTaken,ShotsFired,ShotsHit,Accuracy,MedkitsUsed,PickupsCollected,")
		TEXT("SmallGroups,Hordes,Specials,EnemiesSpawned,HealthDrops,AmmoDrops,SpawnsInSight,MaxEnemiesAlive,")
		TEXT("Decisions,AvgDecisionMicroseconds,IntensityFromDamage,IntensityFromProximity,IntensityFromKills,IntensityFromDeaths,IntensityRemovedByDecay\n"),
		false);

	if (bLogTimeSeries)
	{
		WriteToFile(TEXT("timeseries.csv"),
			TEXT("Label,Director,Skill,Trial,Seed,Time,Intensity,Target,Error,Phase,LastAction,EnemiesAlive,EnemiesNear,Health,Ammo,Medkits,BotState,Kills,Deaths\n"),
			false);
	}

	// Apply parameter overrides (Experiment C) and record the values actually used.
	if (UIntensityModelComponent* Model = Manager->GetIntensityModel())
	{
		if (ProximityWeightOverride >= 0.f) { Model->SetProximityWeight(ProximityWeightOverride); }
		if (DecayRateOverride >= 0.f) { Model->SetDecayRate(DecayRateOverride); }
		WriteToFile(TEXT("config.txt"), FString::Printf(TEXT("ProximityWeight=%.3f\nDecayRate=%.3f\n"),
			Model->GetProximityWeight(), Model->GetDecayRate()), true);
	}

	UGameplayStatics::SetGlobalTimeDilation(this, TimeDilation);

	bRunning = true;
	bFinished = false;
	CurrentTrial = -1;
	UE_LOG(LogTemp, Display, TEXT("ExperimentRunner: starting %d trials, results in %s"), Plan.Num(), *OutputDir);

	StartTrial();
}

void AExperimentRunner::ResetAccumulators()
{
	SampleCount = 0;
	SumAbsError = 0.0;
	SumSquaredError = 0.0;
	SumIntensity = 0.0;
	InBandCount = 0;
	PeakIntensitySum = 0.0;
	PeakSampleCount = 0;
	RelaxIntensitySum = 0.0;
	RelaxSampleCount = 0;
	MaxEnemiesAliveSeen = 0;
	TimeSeriesBuffer.Reset();
}

void AExperimentRunner::StartTrial()
{
	++CurrentTrial;
	if (CurrentTrial >= Plan.Num())
	{
		FinishExperiment();
		return;
	}

	ADirectorManager* M = Manager.Get();
	ASurvivorCharacter* S = Survivor.Get();
	if (!M || !S)
	{
		FinishExperiment();
		return;
	}

	const FTrialSpec& Spec = Plan[CurrentTrial];
	//  Clear the arena
	TArray<AActor*> ToRemove;
	for (TActorIterator<AEnemyCharacter> It(GetWorld()); It; ++It) { ToRemove.Add(*It); }
	for (TActorIterator<APickup> It(GetWorld()); It; ++It) { ToRemove.Add(*It); }
	for (AActor* Actor : ToRemove)
	{
		Actor->Destroy();
	}

	//Reset the survivor and the bot (skill and seed for this trial)
	S->SetBotSkill(Spec.Skill);
	S->ResetForTrial();
	if (ASurvivorAIController* Bot = Cast<ASurvivorAIController>(S->GetController()))
	{
		Bot->ResetForTrial(Spec.Skill, Spec.Seed * 31 + 7);
	}

	// Reset the Director (same seed for every Director on trial k)
	M->SetRandomSeed(Spec.Seed);
	M->SetActiveDirector(Spec.Director);
	M->ResetSpawnStats();
	M->RestartPacing();

	// Start logging
	ResetAccumulators();
	GetWorldTimerManager().SetTimer(LogTimer, this, &AExperimentRunner::LogTick, LogInterval, true);
	GetWorldTimerManager().SetTimer(EndTimer, this, &AExperimentRunner::EndTrial, TrialDuration, false);
}

void AExperimentRunner::LogTick()
{
	ADirectorManager* M = Manager.Get();
	ASurvivorCharacter* S = Survivor.Get();
	if (!M || !S || !Plan.IsValidIndex(CurrentTrial))
	{
		return;
	}

	const FTrialSpec& Spec = Plan[CurrentTrial];
	const float Time = M->GetTrialTime();
	const float Intensity = M->GetIntensity();
	const float Target = M->GetTargetIntensity();
	const float Error = Target - Intensity;
	const EPacingPhase Phase = M->GetPacingPhase();
	const int32 EnemiesAlive = M->GetAliveEnemyCount();

	// Accumulate the trial's tracking metrics
	++SampleCount;
	SumAbsError += FMath::Abs(Error);
	SumSquaredError += Error * Error;
	SumIntensity += Intensity;
	if (FMath::Abs(Error) <= InBandTolerance) { ++InBandCount; }
	if (Phase == EPacingPhase::Peak) { PeakIntensitySum += Intensity;  ++PeakSampleCount; }
	if (Phase == EPacingPhase::Relax) { RelaxIntensitySum += Intensity; ++RelaxSampleCount; }
	MaxEnemiesAliveSeen = FMath::Max(MaxEnemiesAliveSeen, EnemiesAlive);

	if (bLogTimeSeries)
	{
		const ASurvivorAIController* Bot = Cast<ASurvivorAIController>(S->GetController());
		const UIntensityModelComponent* Model = M->GetIntensityModel();

		TimeSeriesBuffer += FString::Printf(TEXT("%s,%s,%.2f,%d,%d,%.1f,%.2f,%.2f,%.2f,%s,%s,%d,%d,%.0f,%d,%d,%s,%d,%d\n"),
			*ExperimentLabel, *DirectorName(Spec.Director), Spec.Skill, Spec.TrialIndex, Spec.Seed,
			Time, Intensity, Target, Error,
			*UEnum::GetDisplayValueAsText(Phase).ToString(),
			*UEnum::GetDisplayValueAsText(M->GetLastAction()).ToString(),
			EnemiesAlive, Model ? Model->GetEnemiesNearby() : 0,
			S->GetHealth(), S->GetAmmo(), S->GetMedkits(),
			Bot ? *UEnum::GetDisplayValueAsText(Bot->GetBotState()).ToString() : TEXT("None"),
			S->GetStats().Kills, S->GetStats().Deaths);
	}
}

void AExperimentRunner::EndTrial()
{
	GetWorldTimerManager().ClearTimer(LogTimer);

	ADirectorManager* M = Manager.Get();
	ASurvivorCharacter* S = Survivor.Get();
	if (M && S && Plan.IsValidIndex(CurrentTrial))
	{
		const FTrialSpec& Spec = Plan[CurrentTrial];
		const FSurvivorStats& Stats = S->GetStats();
		const FDirectorSpawnStats& Spawn = M->GetSpawnStats();
		const FIntensityBreakdown Breakdown = M->GetIntensityModel() ? M->GetIntensityModel()->GetBreakdown() : FIntensityBreakdown();

		const double N = FMath::Max(1, SampleCount);
		const double MAE = SumAbsError / N;
		const double RMSE = FMath::Sqrt(SumSquaredError / N);
		const double InBand = 100.0 * InBandCount / N;
		const double MeanIntensity = SumIntensity / N;
		const double MeanPeak = PeakSampleCount > 0 ? PeakIntensitySum / PeakSampleCount : 0.0;
		const double MeanRelax = RelaxSampleCount > 0 ? RelaxIntensitySum / RelaxSampleCount : 0.0;
		const double Accuracy = Stats.ShotsFired > 0 ? 100.0 * Stats.ShotsHit / Stats.ShotsFired : 0.0;

		FString Line = FString::Printf(TEXT("%s,%s,%.2f,%d,%d,%.0f,%d,%.3f,%.3f,%.2f,%.3f,%.3f,%.3f,"),
			*ExperimentLabel, *DirectorName(Spec.Director), Spec.Skill, Spec.TrialIndex, Spec.Seed,
			TrialDuration, SampleCount, MAE, RMSE, InBand, MeanIntensity, MeanPeak, MeanRelax);

		Line += FString::Printf(TEXT("%d,%d,%.1f,%d,%d,%.2f,%d,%d,"),
			Stats.Kills, Stats.Deaths, Stats.DamageTaken, Stats.ShotsFired, Stats.ShotsHit, Accuracy,
			Stats.MedkitsUsed, Stats.PickupsCollected);

		Line += FString::Printf(TEXT("%d,%d,%d,%d,%d,%d,%d,%d,"),
			Spawn.SmallGroups, Spawn.Hordes, Spawn.Specials, Spawn.EnemiesSpawned,
			Spawn.HealthDrops, Spawn.AmmoDrops, Spawn.SpawnsInSight, MaxEnemiesAliveSeen);

		Line += FString::Printf(TEXT("%d,%.3f,%.2f,%.2f,%.2f,%.2f,%.2f\n"),
			M->GetDecisionCount(), M->GetAverageDecisionMicroseconds(),
			Breakdown.FromDamage, Breakdown.FromProximity, Breakdown.FromKills, Breakdown.FromDeaths, Breakdown.RemovedByDecay);

		WriteToFile(TEXT("summary.csv"), Line, true);

		if (bLogTimeSeries && !TimeSeriesBuffer.IsEmpty())
		{
			WriteToFile(TEXT("timeseries.csv"), TimeSeriesBuffer, true);
			TimeSeriesBuffer.Reset();
		}

		UE_LOG(LogTemp, Display, TEXT("Trial %d/%d done: %s skill %.2f seed %d  MAE %.2f  in-band %.1f%%  deaths %d"),
			CurrentTrial + 1, Plan.Num(), *DirectorName(Spec.Director), Spec.Skill, Spec.Seed, MAE, InBand, Stats.Deaths);
	}

	StartTrial();
}

void AExperimentRunner::FinishExperiment()
{
	GetWorldTimerManager().ClearTimer(LogTimer);
	GetWorldTimerManager().ClearTimer(EndTimer);
	UGameplayStatics::SetGlobalTimeDilation(this, 1.f);

	bRunning = false;
	bFinished = true;

	WriteToFile(TEXT("config.txt"), FString::Printf(TEXT("Finished=%s\n"), *FDateTime::Now().ToString()), true);
	UE_LOG(LogTemp, Display, TEXT("ExperimentRunner: finished %d trials. Results: %s"), Plan.Num(), *OutputDir);

	if (bQuitWhenDone)
	{
		UKismetSystemLibrary::QuitGame(this, nullptr, EQuitPreference::Quit, false);
	}
}

//Output

void AExperimentRunner::WriteToFile(const FString& FileName, const FString& Text, bool bAppend) const
{
	if (OutputDir.IsEmpty())
	{
		return;
	}
	FFileHelper::SaveStringToFile(Text, *(OutputDir / FileName), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM,
		&IFileManager::Get(), bAppend ? FILEWRITE_Append : FILEWRITE_None);
}

FString AExperimentRunner::GetStatusText() const
{
	if (bFinished)
	{
		return FString::Printf(TEXT("EXPERIMENT FINISHED (%d trials) - results in Saved/Experiments"), Plan.Num());
	}
	if (!bRunning || !Plan.IsValidIndex(CurrentTrial))
	{
		return FString();
	}

	const FTrialSpec& Spec = Plan[CurrentTrial];
	const float Time = Manager.IsValid() ? Manager->GetTrialTime() : 0.f;
	const float GameSecondsLeft = (Plan.Num() - CurrentTrial) * TrialDuration - Time;
	const float RealMinutesLeft = GameSecondsLeft / TimeDilation / 60.f;

	return FString::Printf(TEXT("EXPERIMENT %s   trial %d/%d   %s   skill %.2f   seed %d   t %.0f/%.0f s   x%.0f   ~%.0f min left"),
		*ExperimentLabel, CurrentTrial + 1, Plan.Num(), *DirectorName(Spec.Director), Spec.Skill, Spec.Seed,
		Time, TrialDuration, TimeDilation, RealMinutesLeft);
}