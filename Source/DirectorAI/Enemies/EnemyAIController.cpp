#include "EnemyAIController.h"
#include "EnemyCharacter.h"
#include "SurvivorCharacter.h"
#include "EngineUtils.h"
#include "Kismet/GameplayStatics.h"
#include "GameFramework/DamageType.h"
#include "Navigation/PathFollowingComponent.h"
#include "Navigation/CrowdFollowingComponent.h"
#include "TimerManager.h"
#include "Engine/Engine.h"
#include "Engine/World.h"

AEnemyAIController::AEnemyAIController(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	PrimaryActorTick.bCanEverTick = false;
}

void AEnemyAIController::OnPossess(APawn* InPawn)
{
	Super::OnPossess(InPawn);

	// Crowd settings: keep enemies apart from each other while they path.
	if (UCrowdFollowingComponent* Crowd = Cast<UCrowdFollowingComponent>(GetPathFollowingComponent()))
	{
		Crowd->SetCrowdSeparation(true);
		Crowd->SetCrowdSeparationWeight(CrowdSeparationWeight);
	}

	// Start thinking on a repeating timer. The first think is randomly offset so that a horde
	// spawned at the same moment doesn't all think on the same frame (spreads the CPU cost).
	const float FirstDelay = FMath::FRandRange(0.05f, ThinkInterval);
	GetWorldTimerManager().SetTimer(ThinkTimer, this, &AEnemyAIController::Think, ThinkInterval, true, FirstDelay);
}

void AEnemyAIController::OnUnPossess()
{
	GetWorldTimerManager().ClearTimer(ThinkTimer);
	Super::OnUnPossess();
}

void AEnemyAIController::Think()
{
	AEnemyCharacter* Enemy = Cast<AEnemyCharacter>(GetPawn());
	if (!Enemy || Enemy->IsDead())
	{
		return;
	}

	AActor* Target = FindTarget();
	if (!Target)
	{
		StopMovement();
		return;
	}

	const FEnemyStats& Stats = Enemy->GetStats();
	const float Distance = FVector::Dist2D(Enemy->GetActorLocation(), Target->GetActorLocation());

	if (Distance <= Stats.AttackRange)
	{
		// Close enough: stop and attack.
		StopMovement();
		TryAttack(Target);
	}
	else if (GetMoveStatus() == EPathFollowingStatus::Idle)
	{
		// Not moving yet: path to the target across the navmesh.
		// MoveToActor keeps following the target as it moves.
		MoveToActor(Target, Stats.AttackRange * 0.5f);
	}
}

AActor* AEnemyAIController::FindTarget() const
{
	// Hunt the nearest living survivor (works whether a bot or a human controls it).
	const APawn* MyPawn = GetPawn();
	if (!MyPawn)
	{
		return nullptr;
	}

	ASurvivorCharacter* Nearest = nullptr;
	float NearestDistanceSq = TNumericLimits<float>::Max();

	for (TActorIterator<ASurvivorCharacter> It(GetWorld()); It; ++It)
	{
		ASurvivorCharacter* Survivor = *It;
		if (!Survivor || Survivor->IsDead())
		{
			continue;
		}

		const float DistanceSq = FVector::DistSquared(MyPawn->GetActorLocation(), Survivor->GetActorLocation());
		if (DistanceSq < NearestDistanceSq)
		{
			NearestDistanceSq = DistanceSq;
			Nearest = Survivor;
		}
	}
	return Nearest;
}

void AEnemyAIController::TryAttack(AActor* Target)
{
	AEnemyCharacter* Enemy = Cast<AEnemyCharacter>(GetPawn());
	if (!Enemy)
	{
		return;
	}

	const FEnemyStats& Stats = Enemy->GetStats();
	const float Now = GetWorld()->GetTimeSeconds();
	if (Now - LastAttackTime < Stats.AttackCooldown)
	{
		return;   // still cooling down
	}
	LastAttackTime = Now;

	UGameplayStatics::ApplyDamage(Target, Stats.AttackDamage, this, Enemy, UDamageType::StaticClass());

	if (bShowDebugMessages && GEngine)
	{
		GEngine->AddOnScreenDebugMessage(-1, 1.5f, FColor::Red,
			FString::Printf(TEXT("%s hit %s for %.0f"), *Enemy->GetName(), *Target->GetName(), Stats.AttackDamage));
	}
}