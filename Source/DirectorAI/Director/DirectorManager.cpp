#include "DirectorManager.h"
#include "SurvivorCharacter.h"
#include "Components/SceneComponent.h"
#include "EngineUtils.h"
#include "Kismet/GameplayStatics.h"
#include "NavigationSystem.h"
#include "AI/NavigationSystemBase.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "TimerManager.h"

namespace
{
	constexpr int32 IntensityMessageKey = 2002;
}

ADirectorManager::ADirectorManager()
{
	PrimaryActorTick.bCanEverTick = false;   // everything runs on timers 

	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	IntensityModel = CreateDefaultSubobject<UIntensityModelComponent>(TEXT("IntensityModel"));

	EnemyClass = AEnemyCharacter::StaticClass();
	PickupClass = APickup::StaticClass();
}

void ADirectorManager::BeginPlay()
{
	Super::BeginPlay();

	FindSurvivorAndSpawnPoints();
	SetRandomSeed(RandomSeed);
	RestartPacing();

	GetWorldTimerManager().SetTimer(ModelTimer, this, &ADirectorManager::UpdateModels, ModelUpdateInterval, true);

	if (bTestCycle)
	{
		GetWorldTimerManager().SetTimer(TestTimer, this, &ADirectorManager::RunTestCycle, TestInterval, true, 2.f);
	}
}

void ADirectorManager::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	GetWorldTimerManager().ClearTimer(TestTimer);
	GetWorldTimerManager().ClearTimer(ModelTimer);
	Super::EndPlay(EndPlayReason);
}

void ADirectorManager::SetRandomSeed(int32 Seed)
{
	RandomSeed = Seed;
	if (Seed == 0)
	{
		Random.GenerateNewSeed();
	}
	else
	{
		Random.Initialize(Seed);
	}
}

void ADirectorManager::FindSurvivorAndSpawnPoints()
{
	// The survivor the Director is pacing the game for.
	Survivor = nullptr;
	for (TActorIterator<ASurvivorCharacter> It(GetWorld()); It; ++It)
	{
		Survivor = *It;
		break;
	}

	// The intensity model listens to this survivor's damage / kill / death announcements.
	if (IntensityModel)
	{
		IntensityModel->BindToSurvivor(Survivor);
	}

	// Every actor tagged as a spawn point (the Target Points you placed).
	SpawnPoints.Reset();
	TArray<AActor*> Found;
	UGameplayStatics::GetAllActorsWithTag(GetWorld(), SpawnPointTag, Found);
	for (AActor* Point : Found)
	{
		SpawnPoints.Add(Point);
	}

	if (GEngine && (SpawnPoints.Num() == 0 || !Survivor))
	{
		GEngine->AddOnScreenDebugMessage(-1, 10.f, FColor::Red,
			FString::Printf(TEXT("DirectorManager: found %d spawn points and %s survivor"),
				SpawnPoints.Num(), Survivor ? TEXT("a") : TEXT("NO")));
	}
}

//Intensity and pacing

float ADirectorManager::GetIntensity() const
{
	return IntensityModel ? IntensityModel->GetIntensity() : 0.f;
}

float ADirectorManager::GetTrialTime() const
{
	return GetWorld() ? GetWorld()->GetTimeSeconds() - PacingStartTime : 0.f;
}

void ADirectorManager::RestartPacing()
{
	PacingStartTime = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.f;
	if (IntensityModel)
	{
		IntensityModel->ResetIntensity();
	}
	TargetIntensity = PacingCurve.Evaluate(0.f, PacingPhase);
}

void ADirectorManager::UpdateModels()
{
	if (IntensityModel)
	{
		IntensityModel->UpdateIntensity(ModelUpdateInterval);
	}

	TargetIntensity = PacingCurve.Evaluate(GetTrialTime(), PacingPhase);

	if (bShowActionsOnScreen && GEngine)
	{
		GEngine->AddOnScreenDebugMessage(IntensityMessageKey, 1.f, FColor::Yellow,
			FString::Printf(TEXT("Intensity %5.1f   Target %5.1f   Error %+6.1f   Phase %s   t=%.0fs   enemies near %d"),
				GetIntensity(),
				TargetIntensity,
				GetIntensityError(),
				*UEnum::GetDisplayValueAsText(PacingPhase).ToString(),
				GetTrialTime(),
				IntensityModel ? IntensityModel->GetEnemiesNearby() : 0));
	}
}

//Actions

bool ADirectorManager::ExecuteAction(EDirectorAction Action)
{
	if (!Survivor || SpawnPoints.Num() == 0)
	{
		FindSurvivorAndSpawnPoints();
	}

	bool bDidSomething = false;
	int32 Count = 0;

	switch (Action)
	{
	case EDirectorAction::SpawnSmallGroup:
		Count = SpawnEnemies(SmallGroupSize, EEnemyType::Common);
		if (Count > 0) { ++SpawnStats.SmallGroups; bDidSomething = true; }
		break;

	case EDirectorAction::SpawnHorde:
		Count = SpawnEnemies(HordeSize, EEnemyType::Common);
		if (Count > 0) { ++SpawnStats.Hordes; bDidSomething = true; }
		break;

	case EDirectorAction::SpawnSpecial:
		Count = SpawnEnemies(1, EEnemyType::Special);
		if (Count > 0) { ++SpawnStats.Specials; bDidSomething = true; }
		break;

	case EDirectorAction::DropHealth:
		bDidSomething = DropPickup(EPickupType::Health);
		if (bDidSomething) { ++SpawnStats.HealthDrops; Count = 1; }
		break;

	case EDirectorAction::DropAmmo:
		bDidSomething = DropPickup(EPickupType::Ammo);
		if (bDidSomething) { ++SpawnStats.AmmoDrops; Count = 1; }
		break;

	case EDirectorAction::None:
	default:
		break;
	}

	ShowAction(FString::Printf(TEXT("Director: %s -> %d  (enemies alive %d/%d)"),
		*UEnum::GetDisplayValueAsText(Action).ToString(), Count, GetAliveEnemyCount(), MaxEnemiesAlive));

	return bDidSomething;
}

int32 ADirectorManager::SpawnEnemies(int32 Count, EEnemyType Type)
{
	if (!EnemyClass || SpawnPoints.Num() == 0)
	{
		return 0;
	}

	//the cap: only spawn as many as are allowed.
	const int32 Allowed = FMath::Min(Count, MaxEnemiesAlive - GetAliveEnemyCount());
	if (Allowed <= 0)
	{
		return 0;
	}

	bool bPointHidden = false;
	AActor* Point = ChooseSpawnPoint(bPointHidden);
	if (!Point)
	{
		return 0;
	}

	int32 Spawned = 0;
	for (int32 Index = 0; Index < Allowed; ++Index)
	{
		// Scatter the group around the spawn point (on the navmesh).
		FVector Location;
		if (!FindNavPointNear(Point->GetActorLocation(), GroupScatterRadius, Location))
		{
			Location = Point->GetActorLocation();
		}
		Location.Z += 130.f;   // start just above the floor (taller than the biggest enemy's half height)

		const FTransform SpawnTransform(FRotator::ZeroRotator, Location);

		// Deferred spawn: set the type BEFORE the enemy finishes spawning, so it appears with the right stats and look.
		AEnemyCharacter* Enemy = GetWorld()->SpawnActorDeferred<AEnemyCharacter>(
			EnemyClass, SpawnTransform, this, nullptr, ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButDontSpawnIfColliding);
		if (!Enemy)
		{
			continue;
		}

		Enemy->SetEnemyType(Type);
		Enemy->FinishSpawning(SpawnTransform);

		if (IsValid(Enemy))   // FinishSpawning removes it if there was no room
		{
			SpawnedEnemies.Add(Enemy);
			++Spawned;
		}
	}

	SpawnStats.EnemiesSpawned += Spawned;
	if (Spawned > 0 && !bPointHidden)
	{
		++SpawnStats.SpawnsInSight;
	}
	return Spawned;
}

bool ADirectorManager::DropPickup(EPickupType Type)
{
	if (!PickupClass || !Survivor || GetAlivePickupCount() >= MaxPickupsAlive)
	{
		return false;
	}

	UNavigationSystemV1* NavSystem = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld());
	if (!NavSystem)
	{
		return false;
	}

	// Try a few random spots roughly PickupDropDistance away from the survivor.
	for (int32 Attempt = 0; Attempt < 12; ++Attempt)
	{
		const float Angle = Random.FRandRange(0.f, 360.f);
		const float Distance = Random.FRandRange(PickupDropDistance * 0.75f, PickupDropDistance * 1.25f);
		const FVector Candidate = Survivor->GetActorLocation()
			+ FVector::ForwardVector.RotateAngleAxis(Angle, FVector::UpVector) * Distance;

		FNavLocation PointOnNavmesh;
		if (!NavSystem->ProjectPointToNavigation(Candidate, PointOnNavmesh, FVector(100.f, 100.f, 300.f)))
		{
			continue;
		}

		const FTransform SpawnTransform(FRotator::ZeroRotator, PointOnNavmesh.Location + FVector(0.f, 0.f, 50.f));
		APickup* Pickup = GetWorld()->SpawnActorDeferred<APickup>(
			PickupClass, SpawnTransform, this, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		if (!Pickup)
		{
			continue;
		}

		Pickup->SetPickupType(Type);
		Pickup->FinishSpawning(SpawnTransform);
		SpawnedPickups.Add(Pickup);
		return true;
	}
	return false;
}

AActor* ADirectorManager::ChooseSpawnPoint(bool& bOutHidden)
{
	bOutHidden = false;
	if (SpawnPoints.Num() == 0)
	{
		return nullptr;
	}

	const FVector SurvivorLocation = Survivor ? Survivor->GetActorLocation() : FVector::ZeroVector;

	TArray<AActor*> HiddenPoints;
	TArray<AActor*> VisiblePoints;
	AActor* Farthest = nullptr;
	float FarthestDistance = -1.f;

	for (AActor* Point : SpawnPoints)
	{
		if (!Point)
		{
			continue;
		}

		const float Distance = FVector::Dist2D(SurvivorLocation, Point->GetActorLocation());
		if (Distance > FarthestDistance)
		{
			FarthestDistance = Distance;
			Farthest = Point;
		}

		if (Distance < MinSpawnDistance)
		{
			continue;   // too close: never spawn here
		}

		if (IsVisibleToSurvivor(Point->GetActorLocation()))
		{
			VisiblePoints.Add(Point);
		}
		else
		{
			HiddenPoints.Add(Point);
		}
	}

	// Prefer points the survivor can't see; otherwise use a visible one; as a last resort, the farthest point.
	if (HiddenPoints.Num() > 0)
	{
		bOutHidden = true;
		return HiddenPoints[Random.RandRange(0, HiddenPoints.Num() - 1)];
	}
	if (VisiblePoints.Num() > 0)
	{
		return VisiblePoints[Random.RandRange(0, VisiblePoints.Num() - 1)];
	}
	return Farthest;
}

bool ADirectorManager::IsVisibleToSurvivor(const FVector& Point) const
{
	if (!Survivor)
	{
		return false;
	}

	FCollisionObjectQueryParams Blockers;
	Blockers.AddObjectTypesToQuery(ECC_WorldStatic);   // only walls and cover block sight

	FCollisionQueryParams Params(SCENE_QUERY_STAT(DirectorSpawnSight), false, Survivor);

	FHitResult Hit;
	const FVector Eye = Survivor->GetActorLocation();
	const FVector Target = Point + FVector(0.f, 0.f, 100.f);   // roughly an enemy's body height
	return !GetWorld()->LineTraceSingleByObjectType(Hit, Eye, Target, Blockers, Params);
}

bool ADirectorManager::FindNavPointNear(const FVector& Centre, float Radius, FVector& OutPoint)
{
	UNavigationSystemV1* NavSystem = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld());
	if (!NavSystem)
	{
		return false;
	}

	for (int32 Attempt = 0; Attempt < 8; ++Attempt)
	{
		const float Angle = Random.FRandRange(0.f, 360.f);
		const float Distance = Random.FRandRange(0.f, Radius);
		const FVector Candidate = Centre + FVector::ForwardVector.RotateAngleAxis(Angle, FVector::UpVector) * Distance;

		FNavLocation PointOnNavmesh;
		if (NavSystem->ProjectPointToNavigation(Candidate, PointOnNavmesh, FVector(100.f, 100.f, 300.f)))
		{
			OutPoint = PointOnNavmesh.Location;
			return true;
		}
	}
	return false;
}

int32 ADirectorManager::GetAliveEnemyCount() const
{
	// Counts every living enemy in the arena 
	int32 Alive = 0;
	for (TActorIterator<AEnemyCharacter> It(GetWorld()); It; ++It)
	{
		if (*It && !It->IsDead())
		{
			++Alive;
		}
	}
	return Alive;
}

int32 ADirectorManager::GetAlivePickupCount()
{
	SpawnedPickups.RemoveAll([](const TWeakObjectPtr<APickup>& Pickup) { return !Pickup.IsValid(); });
	return SpawnedPickups.Num();
}

void ADirectorManager::ClearSpawned()
{
	for (const TWeakObjectPtr<AEnemyCharacter>& Enemy : SpawnedEnemies)
	{
		if (Enemy.IsValid())
		{
			Enemy->Destroy();
		}
	}
	for (const TWeakObjectPtr<APickup>& Pickup : SpawnedPickups)
	{
		if (Pickup.IsValid())
		{
			Pickup->Destroy();
		}
	}
	SpawnedEnemies.Reset();
	SpawnedPickups.Reset();
}

void ADirectorManager::RunTestCycle()
{
	static const EDirectorAction TestSequence[] =
	{
		EDirectorAction::SpawnSmallGroup,
		EDirectorAction::DropAmmo,
		EDirectorAction::SpawnHorde,
		EDirectorAction::DropHealth,
		EDirectorAction::SpawnSpecial
	};

	ExecuteAction(TestSequence[TestStep % UE_ARRAY_COUNT(TestSequence)]);
	++TestStep;
}

void ADirectorManager::ShowAction(const FString& Message) const
{
	if (bShowActionsOnScreen && GEngine)
	{
		GEngine->AddOnScreenDebugMessage(-1, 5.f, FColor::Orange, Message);
	}
}