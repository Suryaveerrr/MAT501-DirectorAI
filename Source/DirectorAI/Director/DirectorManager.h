#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "EnemyCharacter.h"
#include "Pickup.h"
#include "DirectorManager.generated.h"

class ASurvivorCharacter;

/* Everything the Director can do. These are the leaves of the decision tree. */
UENUM(BlueprintType)
enum class EDirectorAction : uint8
{
	None            UMETA(DisplayName = "Do nothing"),
	SpawnSmallGroup UMETA(DisplayName = "Spawn small group"),
	SpawnHorde      UMETA(DisplayName = "Spawn horde"),
	SpawnSpecial    UMETA(DisplayName = "Spawn special"),
	DropHealth      UMETA(DisplayName = "Drop health"),
	DropAmmo        UMETA(DisplayName = "Drop ammo")
};

/* Counts of what the Director has done during a trial */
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

	/* Spawns that had to use a spawn point the survivor could see  */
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

	/* Enemies currently alive in the arena (an input to the Director's decisions). */
	int32 GetAliveEnemyCount() const;

	/* Pickups spawned by the Director that are still waiting to be collected. */
	int32 GetAlivePickupCount();

	ASurvivorCharacter* GetSurvivor() const { return Survivor; }
	const FDirectorSpawnStats& GetSpawnStats() const { return SpawnStats; }
	void ResetSpawnStats() { SpawnStats = FDirectorSpawnStats(); }

	/* Seeds the Director's random choices (spawn point, scatter, drop position). 0 = random each run. */
	void SetRandomSeed(int32 Seed);

	/* Removes every enemy and pickup the Director spawned (used between experiment trials). */
	void ClearSpawned();

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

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
	/* Never have more than this many enemies alive at once. */
	UPROPERTY(EditAnywhere, Category = "Director|Rules", meta = (ClampMin = "1"))
	int32 MaxEnemiesAlive = 30;

	/* Never have more than this many uncollected Director pickups at once. */
	UPROPERTY(EditAnywhere, Category = "Director|Rules", meta = (ClampMin = "0"))
	int32 MaxPickupsAlive = 4;

	/* Enemies never spawn closer than this to the survivor. */
	UPROPERTY(EditAnywhere, Category = "Director|Rules", meta = (ClampMin = "0", Units = "cm"))
	float MinSpawnDistance = 1200.f;

	/* Members of a group are scattered within this radius of the chosen spawn point. */
	UPROPERTY(EditAnywhere, Category = "Director|Rules", meta = (ClampMin = "0", Units = "cm"))
	float GroupScatterRadius = 300.f;

	/*Pickups are dropped roughly this far from the survivor (+/- 25%). */
	UPROPERTY(EditAnywhere, Category = "Director|Rules", meta = (ClampMin = "100", Units = "cm"))
	float PickupDropDistance = 800.f;

	/*Actor tag that marks spawn points in the level. */
	UPROPERTY(EditAnywhere, Category = "Director|Rules")
	FName SpawnPointTag = TEXT("Spawn");

	/*Seed for the Director's random choices. 0 = different every run. */
	UPROPERTY(EditAnywhere, Category = "Director|Rules")
	int32 RandomSeed = 0;

	//Test mode
	/* Cycle through every action on a timer to test spawning. */
	UPROPERTY(EditAnywhere, Category = "Director|Test")
	bool bTestCycle = true;

	UPROPERTY(EditAnywhere, Category = "Director|Test", meta = (ClampMin = "0.5", Units = "s"))
	float TestInterval = 6.f;

	//Debug 
	UPROPERTY(EditAnywhere, Category = "Director|Debug")
	bool bShowActionsOnScreen = true;

	/** Live statistics (visible while playing). */
	UPROPERTY(VisibleInstanceOnly, Category = "Director|State")
	FDirectorSpawnStats SpawnStats;

private:
	void FindSurvivorAndSpawnPoints();

	/* Spawns up to Count enemies of a type around one chosen spawn point. Returns how many were spawned. */
	int32 SpawnEnemies(int32 Count, EEnemyType Type);

	/* Drops one pickup on the navmesh near the survivor. */
	bool DropPickup(EPickupType Type);

	/* Picks a spawn point: hidden from the survivor if possible, never closer than MinSpawnDistance. */
	AActor* ChooseSpawnPoint(bool& bOutHidden);

	/* True if nothing static (walls/cover) blocks the line from the survivor to this point. */
	bool IsVisibleToSurvivor(const FVector& Point) const;

	/* Random point on the navmesh within Radius of Centre. */
	bool FindNavPointNear(const FVector& Centre, float Radius, FVector& OutPoint);

	void RunTestCycle();
	void ShowAction(const FString& Message) const;

	UPROPERTY()
	TObjectPtr<ASurvivorCharacter> Survivor;

	UPROPERTY()
	TArray<TObjectPtr<AActor>> SpawnPoints;

	TArray<TWeakObjectPtr<AEnemyCharacter>> SpawnedEnemies;
	TArray<TWeakObjectPtr<APickup>> SpawnedPickups;
	FRandomStream Random;
	FTimerHandle TestTimer;
	int32 TestStep = 0;
};