#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "../Director/DirectorPolicyComponent.h"
#include "ExperimentRunner.generated.h"

class ADirectorManager;
class ASurvivorCharacter;

UCLASS()
class DIRECTORAI_API AExperimentRunner : public AActor
{
	GENERATED_BODY()

public:
	AExperimentRunner();

	bool IsRunning() const { return bRunning; }
	bool IsFinished() const { return bFinished; }

	/* One-line progress text for the HUD (empty when no experiment is active). */
	FString GetStatusText() const;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/* Start the experiment when play begins (or pass -Experiment on the command line). Off = normal play. */
	UPROPERTY(EditAnywhere, Category = "Experiment")
	bool bRunOnStart = false;

	/*Name used for the output folder and the Label column. */
	UPROPERTY(EditAnywhere, Category = "Experiment")
	FString ExperimentLabel = TEXT("ExpA");

	UPROPERTY(EditAnywhere, Category = "Experiment")
	TArray<EDirectorType> Directors;

	UPROPERTY(EditAnywhere, Category = "Experiment")
	TArray<float> Skills;

	UPROPERTY(EditAnywhere, Category = "Experiment", meta = (ClampMin = "1"))
	int32 TrialsPerCondition = 30;

	/* Length of each trial in game seconds. */
	UPROPERTY(EditAnywhere, Category = "Experiment", meta = (ClampMin = "10", Units = "s"))
	float TrialDuration = 240.f;

	/* Time between time-series rows (game seconds). */
	UPROPERTY(EditAnywhere, Category = "Experiment", meta = (ClampMin = "0.1", Units = "s"))
	float LogInterval = 1.f;

	/* Game speed multiplier while the experiment runs. */
	UPROPERTY(EditAnywhere, Category = "Experiment", meta = (ClampMin = "1", ClampMax = "20"))
	float TimeDilation = 8.f;

	/* Trial k uses seed BaseSeed + k (the same for every Director and skill). */
	UPROPERTY(EditAnywhere, Category = "Experiment")
	int32 BaseSeed = 1000;

	UPROPERTY(EditAnywhere, Category = "Experiment")
	bool bLogTimeSeries = true;

	/* |error| at or below this counts as "on target". */
	UPROPERTY(EditAnywhere, Category = "Experiment", meta = (ClampMin = "0"))
	float InBandTolerance = 10.f;

	/* Close the game when the experiment finishes (useful for overnight runs of the packaged .exe). */
	UPROPERTY(EditAnywhere, Category = "Experiment")
	bool bQuitWhenDone = false;

private:
	struct FTrialSpec
	{
		EDirectorType Director;
		float Skill;
		int32 TrialIndex;
		int32 Seed;
	};

	void ApplyCommandLine();
	void StartExperiment();
	void StartTrial();
	void LogTick();
	void EndTrial();
	void FinishExperiment();
	void ResetAccumulators();
	void WriteToFile(const FString& FileName, const FString& Text, bool bAppend) const;

	static FString DirectorName(EDirectorType Type);
	static bool ParseDirector(const FString& Text, EDirectorType& OutType);

	TWeakObjectPtr<ADirectorManager> Manager;
	TWeakObjectPtr<ASurvivorCharacter> Survivor;

	TArray<FTrialSpec> Plan;
	int32 CurrentTrial = -1;
	bool bRunning = false;
	bool bFinished = false;
	float ProximityWeightOverride = -1.f;
	float DecayRateOverride = -1.f;

	FString OutputDir;
	FString TimeSeriesBuffer;

	FTimerHandle StartTimer;
	FTimerHandle LogTimer;
	FTimerHandle EndTimer;

	// Per-trial accumulators
	int32 SampleCount = 0;
	double SumAbsError = 0.0;
	double SumSquaredError = 0.0;
	double SumIntensity = 0.0;
	int32 InBandCount = 0;
	double PeakIntensitySum = 0.0;
	int32 PeakSampleCount = 0;
	double RelaxIntensitySum = 0.0;
	int32 RelaxSampleCount = 0;
	int32 MaxEnemiesAliveSeen = 0;
};