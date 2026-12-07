#include "DirectorManager.h"
#include "SurvivorCharacter.h"
#include "Components/SceneComponent.h"
#include "EngineUtils.h"
#include "Kismet/GameplayStatics.h"
#include "NavigationSystem.h"
#include "AI/NavigationSystemBase.h"
#include "NavigationPath.h"
#include "HAL/PlatformTime.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "TimerManager.h"

namespace
{
	constexpr int32 IntensityMessageKey = 2002;
	constexpr int32 DecisionMessageKey = 2003;
}

ADirectorManager::ADirectorManager()
{
	PrimaryActorTick.bCanEverTick = false;   // everything runs on timers

	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	IntensityModel = CreateDefaultSubobject<UIntensityModelComponent>(TEXT("IntensityModel"));
	DecisionTreeDirector = CreateDefaultSubobject<UDecisionTreeDirectorComponent>(TEXT("DecisionTreeDirector"));
	FixedScheduleDirector = CreateDefaultSubobject<UFixedScheduleDirectorComponent>(TEXT("FixedScheduleDirector"));
	RandomDirector = CreateDefaultSubobject<URandomDirectorComponent>(TEXT("RandomDirector"));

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
	GetWorldTimerManager().SetTimer(DecisionTimer, this, &ADirectorManager::MakeDecision, DecisionInterval, true, DecisionInterval);
}

void ADirectorManager::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	GetWorldTimerManager().ClearTimer(ModelTimer);
	GetWorldTimerManager().ClearTimer(DecisionTimer);
	Super::EndPlay(EndPlayReason);
}

void ADirectorManager::SetRandomSeed(int32 Seed)
{
	RandomSeed = Seed;
	if (Seed == 0)
	{
		Random.GenerateNewSeed();
		PolicyRandom.GenerateNewSeed();
	}
	else
	{
		Random.Initialize(Seed);
		PolicyRandom.Initialize(Seed + 7919);   // different, but still repeatable
	}
}

void ADirectorManager::FindSurvivorAndSpawnPoints()
{
	Survivor = nullptr;
	for (TActorIterator<ASurvivorCharacter> It(GetWorld()); It; ++It)
	{
		Survivor = *It;
		break;
	}

	if (IntensityModel)
	{
		IntensityModel->BindToSurvivor(Survivor);
	}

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

	// Decision bookkeeping
	LastSpawnTrialTime = -1000.f;
	LastSpecialTrialTime = -1000.f;
	LastAction = EDirectorAction::None;
	LastExplanation.Reset();
	DecisionCount = 0;
	TotalDecisionSeconds = 0.0;
	AverageDecisionMicroseconds = 0.f;

	if (DecisionTreeDirector) { DecisionTreeDirector->ResetPolicy(); }
	if (FixedScheduleDirector) { FixedScheduleDirector->ResetPolicy(); }
	if (RandomDirector) { RandomDirector->ResetPolicy(); }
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

//Decisions 

UDirectorPolicyComponent* ADirectorManager::GetActivePolicy() const
{
	switch (ActiveDirector)
	{
	case EDirectorType::DecisionTree:  return DecisionTreeDirector;
	case EDirectorType::FixedSchedule: return FixedScheduleDirector;
	case EDirectorType::Random:        return RandomDirector;
	default:                           return nullptr;
	}
}

void ADirectorManager::SetActiveDirector(EDirectorType NewType)
{
	ActiveDirector = NewType;
	if (UDirectorPolicyComponent* Policy = GetActivePolicy())
	{
		Policy->ResetPolicy();
	}
}

FDirectorContext ADirectorManager::BuildContext()
{
	FDirectorContext Context;
	Context.TrialTime = GetTrialTime();
	Context.Intensity = GetIntensity();
	Context.TargetIntensity = TargetIntensity;
	Context.IntensityError = TargetIntensity - Context.Intensity;
	Context.Phase = PacingPhase;

	if (Survivor)
	{
		Context.SurvivorHealth = Survivor->IsDead() ? 0.f : Survivor->GetHealthFraction();
		Context.SurvivorAmmo = Survivor->GetAmmoFraction();
		Context.SurvivorMedkits = Survivor->GetMedkits();
	}

	Context.EnemiesAlive = GetAliveEnemyCount();
	Context.PickupsAlive = GetAlivePickupCount();
	Context.TimeSinceLastSpawn = Context.TrialTime - LastSpawnTrialTime;
	Context.TimeSinceLastSpecial = Context.TrialTime - LastSpecialTrialTime;
	return Context;
}

void ADirectorManager::MakeDecision()
{
	UDirectorPolicyComponent* Policy = GetActivePolicy();
	if (!Policy)
	{
		LastAction = EDirectorAction::None;
		LastExplanation = TEXT("Director is off");
		ShowDecision();
		return;
	}

	const FDirectorContext Context = BuildContext();

	// Time only the decision itself (not the spawning) for the computational-cost experiment.
	FString Explanation;
	const double StartTime = FPlatformTime::Seconds();
	const EDirectorAction Action = Policy->Decide(Context, PolicyRandom, Explanation);
	TotalDecisionSeconds += FPlatformTime::Seconds() - StartTime;

	++DecisionCount;
	AverageDecisionMicroseconds = static_cast<float>(TotalDecisionSeconds / DecisionCount * 1000000.0);

	LastAction = Action;
	LastExplanation = Explanation;

	if (Action != EDirectorAction::None)
	{
		ExecuteAction(Action);
	}
	ShowDecision();
}

// Actions 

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
		if (Count > 0) { ++SpawnStats.Specials; bDidSomething = true; LastSpecialTrialTime = GetTrialTime(); }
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
		return false;
	}

	// Any enemy spawn restarts the "time since last spawn" clock used by the decision tree.
	if (Count > 0 && (Action == EDirectorAction::SpawnSmallGroup || Action == EDirectorAction::SpawnHorde || Action == EDirectorAction::SpawnSpecial))
	{
		LastSpawnTrialTime = GetTrialTime();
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
		FVector Location;
		if (!FindNavPointNear(Point->GetActorLocation(), GroupScatterRadius, Location))
		{
			Location = Point->GetActorLocation();
		}
		Location.Z += 130.f;

		const FTransform SpawnTransform(FRotator::ZeroRotator, Location);

		AEnemyCharacter* Enemy = GetWorld()->SpawnActorDeferred<AEnemyCharacter>(
			EnemyClass, SpawnTransform, this, nullptr, ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButDontSpawnIfColliding);
		if (!Enemy)
		{
			continue;
		}

		Enemy->SetEnemyType(Type);
		Enemy->FinishSpawning(SpawnTransform);

		if (IsValid(Enemy))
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

		const UNavigationPath* Path = UNavigationSystemV1::FindPathToLocationSynchronously(GetWorld(), Survivor->GetActorLocation(), PointOnNavmesh.Location);
		if (!Path || !Path->IsValid() || Path->IsPartial())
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
			continue;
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
	Blockers.AddObjectTypesToQuery(ECC_WorldStatic);

	FCollisionQueryParams Params(SCENE_QUERY_STAT(DirectorSpawnSight), false, Survivor);

	FHitResult Hit;
	const FVector Eye = Survivor->GetActorLocation();
	const FVector Target = Point + FVector(0.f, 0.f, 100.f);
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

//On-screen debug 

void ADirectorManager::ShowAction(const FString& Message) const
{
	if (bShowActionsOnScreen && GEngine)
	{
		GEngine->AddOnScreenDebugMessage(-1, 5.f, FColor::Orange, Message);
	}
}

void ADirectorManager::ShowDecision() const
{
	if (!bShowActionsOnScreen || !GEngine)
	{
		return;
	}

	const UDirectorPolicyComponent* Policy = GetActivePolicy();
	GEngine->AddOnScreenDebugMessage(DecisionMessageKey, 2.f, FColor::Magenta,
		FString::Printf(TEXT("Director [%s]: %s"),
			Policy ? *Policy->GetPolicyName() : TEXT("Off"),
			*LastExplanation));
}