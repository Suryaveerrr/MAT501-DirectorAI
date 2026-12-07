#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "EnemyCharacter.h"
#include "Pickup.h"
#include "IntensityModelComponent.h"
#include "DirectorPolicyComponent.h"
#include "DirectorManager.generated.h"

class ASurvivorCharacter;

/* Counts of what the Director has done during a trial (used in the results). */
USTRUCT(BlueprintType)
struct FDirectorSpawnStats
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Stats") int32 SmallGroups = 0;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Stats") int32 Hordes = 0;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Stats") int32 Specials = 0;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Stats") int32 EnemiesSpawned = 0;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Stats") int32 HealthDrops = 0;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Stats") int32 AmmoDrops = 0;

	/* Spawns that had to use a spawn point the survivor could see (no hidden point was available). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Stats") int32 SpawnsInSight = 0;
};

UCLASS()
class DIRECTORAI_API ADirectorManager : public AActor
{
	GENERATED_BODY()

public:
	ADirectorManager();

	/* Carries out one Director action. Returns true if anything was spawned or dropped. */
	bool ExecuteAction(EDirectorAction Action);

	/* Enemies currently alive in the arena. */
	int32 GetAliveEnemyCount() const;

	/* Pickups spawned by the Director that are still waiting to be collected. */
	int32 GetAlivePickupCount();

	ASurvivorCharacter* GetSurvivor() const { return Survivor; }
	const FDirectorSpawnStats& GetSpawnStats() const { return SpawnStats; }
	void ResetSpawnStats() { SpawnStats = FDirectorSpawnStats(); }

	//Intensity and pacing
	float GetIntensity() const;
	float GetTargetIntensity() const { return TargetIntensity; }
	/* e = T - I. Positive: player calmer than wanted. Negative: more stressed than wanted. */
	float GetIntensityError() const { return TargetIntensity - GetIntensity(); }
	EPacingPhase GetPacingPhase() const { return PacingPhase; }
	/* Seconds since the pacing clock was (re)started. */
	float GetTrialTime() const;
	UIntensityModelComponent* GetIntensityModel() const { return IntensityModel; }

	//Director (decision making) 
	void SetActiveDirector(EDirectorType NewType);
	EDirectorType GetActiveDirector() const { return ActiveDirector; }
	UDirectorPolicyComponent* GetActivePolicy() const;
	UDecisionTreeDirectorComponent* GetDecisionTreeDirector() const { return DecisionTreeDirector; }
	EDirectorAction GetLastAction() const { return LastAction; }
	const FString& GetLastExplanation() const { return LastExplanation; }
	int32 GetDecisionCount() const { return DecisionCount; }
	float GetAverageDecisionMicroseconds() const { return AverageDecisionMicroseconds; }

	/* Snapshot of the current situation (the decision tree's inputs). */
	FDirectorContext BuildContext();

	/* Restarts the pacing clock and resets intensity, decision stats and policies (start of a trial). */
	void RestartPacing();

	/* Seeds the Director's random choices. 0 = random each run. */
	void SetRandomSeed(int32 Seed);

	/* Removes every enemy and pickup the Director spawned (used between experiment trials). */
	void ClearSpawned();

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	//Components 
	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UIntensityModelComponent> IntensityModel;

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UDecisionTreeDirectorComponent> DecisionTreeDirector;

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UFixedScheduleDirectorComponent> FixedScheduleDirector;

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<URandomDirectorComponent> RandomDirector;

	//Director 
	/* Which Director is in charge. */
	UPROPERTY(EditAnywhere, Category = "Director")
	EDirectorType ActiveDirector = EDirectorType::DecisionTree;

	/* How often the Director makes a decision. */
	UPROPERTY(EditAnywhere, Category = "Director", meta = (ClampMin = "0.1", Units = "s"))
	float DecisionInterval = 1.f;

	//Pacing
	/* The designer's target intensity over time. */
	UPROPERTY(EditAnywhere, Category = "Director|Pacing")
	FPacingCurve PacingCurve;

	/* How often intensity and target are updated. */
	UPROPERTY(EditAnywhere, Category = "Director|Pacing", meta = (ClampMin = "0.02", Units = "s"))
	float ModelUpdateInterval = 0.1f;

	//What to spawn
	UPROPERTY(EditAnywhere, Category = "Director|Spawning")
	TSubclassOf<AEnemyCharacter> EnemyClass;

	UPROPERTY(EditAnywhere, Category = "Director|Spawning")
	TSubclassOf<APickup> PickupClass;

	UPROPERTY(EditAnywhere, Category = "Director|Spawning", meta = (ClampMin = "1"))
	int32 SmallGroupSize = 3;

	UPROPERTY(EditAnywhere, Category = "Director|Spawning", meta = (ClampMin = "1"))
	int32 HordeSize = 10;

	//Fairness rules
	UPROPERTY(EditAnywhere, Category = "Director|Rules", meta = (ClampMin = "1"))
	int32 MaxEnemiesAlive = 30;

	UPROPERTY(EditAnywhere, Category = "Director|Rules", meta = (ClampMin = "0"))
	int32 MaxPickupsAlive = 4;

	UPROPERTY(EditAnywhere, Category = "Director|Rules", meta = (ClampMin = "0", Units = "cm"))
	float MinSpawnDistance = 1200.f;

	UPROPERTY(EditAnywhere, Category = "Director|Rules", meta = (ClampMin = "0", Units = "cm"))
	float GroupScatterRadius = 300.f;

	UPROPERTY(EditAnywhere, Category = "Director|Rules", meta = (ClampMin = "100", Units = "cm"))
	float PickupDropDistance = 800.f;

	UPROPERTY(EditAnywhere, Category = "Director|Rules")
	FName SpawnPointTag = TEXT("Spawn");

	/* Seed for the Director's random choices. 0 = different every run. */
	UPROPERTY(EditAnywhere, Category = "Director|Rules")
	int32 RandomSeed = 0;

	//Debug 
	UPROPERTY(EditAnywhere, Category = "Director|Debug")
	bool bShowActionsOnScreen = true;

	//Live state 
	UPROPERTY(VisibleInstanceOnly, Category = "Director|State")
	FDirectorSpawnStats SpawnStats;

	UPROPERTY(VisibleInstanceOnly, Category = "Director|State")
	float TargetIntensity = 0.f;

	UPROPERTY(VisibleInstanceOnly, Category = "Director|State")
	EPacingPhase PacingPhase = EPacingPhase::BuildUp;

	UPROPERTY(VisibleInstanceOnly, Category = "Director|State")
	EDirectorAction LastAction = EDirectorAction::None;

	UPROPERTY(VisibleInstanceOnly, Category = "Director|State")
	FString LastExplanation;

	UPROPERTY(VisibleInstanceOnly, Category = "Director|State")
	int32 DecisionCount = 0;

	/* Average CPU time per decision (for the computational-cost experiment). */
	UPROPERTY(VisibleInstanceOnly, Category = "Director|State")
	float AverageDecisionMicroseconds = 0.f;

private:
	void FindSurvivorAndSpawnPoints();

	/* Updates the intensity model and the target/phase. Runs every ModelUpdateInterval. */
	void UpdateModels();

	/* Asks the active policy for an action and carries it out. Runs every DecisionInterval. */
	void MakeDecision();

	int32 SpawnEnemies(int32 Count, EEnemyType Type);
	bool DropPickup(EPickupType Type);
	AActor* ChooseSpawnPoint(bool& bOutHidden);
	bool IsVisibleToSurvivor(const FVector& Point) const;
	bool FindNavPointNear(const FVector& Centre, float Radius, FVector& OutPoint);

	void ShowAction(const FString& Message) const;
	void ShowDecision() const;

	UPROPERTY()
	TObjectPtr<ASurvivorCharacter> Survivor;

	UPROPERTY()
	TArray<TObjectPtr<AActor>> SpawnPoints;

	TArray<TWeakObjectPtr<AEnemyCharacter>> SpawnedEnemies;
	TArray<TWeakObjectPtr<APickup>> SpawnedPickups;

	/* Random stream for spawn placement. */
	FRandomStream Random;
	/* Separate stream for policies (the Random baseline), so its rolls don't change spawn positions. */
	FRandomStream PolicyRandom;

	FTimerHandle ModelTimer;
	FTimerHandle DecisionTimer;
	float PacingStartTime = 0.f;
	float LastSpawnTrialTime = -1000.f;
	float LastSpecialTrialTime = -1000.f;
	double TotalDecisionSeconds = 0.0;
};