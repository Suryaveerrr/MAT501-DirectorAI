#include "SurvivorAIController.h"
#include "SurvivorCharacter.h"
#include "EnemyCharacter.h"
#include "Pickup.h"
#include "EngineUtils.h"
#include "NavigationSystem.h"
#include "AI/NavigationSystemBase.h"
#include "Navigation/PathFollowingComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "TimerManager.h"

namespace
{
	constexpr int32 BotStateMessageKey = 1002;
	constexpr int32 BotSkillMessageKey = 1003;
	constexpr int32 BotSupplyMessageKey = 1004;
}

ASurvivorAIController::ASurvivorAIController()
{
	PrimaryActorTick.bCanEverTick = false;   // thinks on a timer instead
}

void ASurvivorAIController::OnPossess(APawn* InPawn)
{
	Super::OnPossess(InPawn);

	// Take the skill level stored on the survivor placed in the level.
	if (const ASurvivorCharacter* Survivor = Cast<ASurvivorCharacter>(InPawn))
	{
		Skill = Survivor->GetBotSkill();
	}

	SetRandomSeed(RandomSeed);
	State = EBotState::Explore;

	GetWorldTimerManager().SetTimer(ThinkTimer, this, &ASurvivorAIController::Think, ThinkInterval, true);
	ShowSkillSummary();
	ShowState();
}

void ASurvivorAIController::OnUnPossess()
{
	GetWorldTimerManager().ClearTimer(ThinkTimer);
	Super::OnUnPossess();
}

void ASurvivorAIController::SetSkill(float NewSkill)
{
	Skill = FMath::Clamp(NewSkill, 0.f, 1.f);
	ShowSkillSummary();
}

void ASurvivorAIController::SetRandomSeed(int32 Seed)
{
	RandomSeed = Seed;
	if (Seed == 0)
	{
		Random.GenerateNewSeed();   // different every run
	}
	else
	{
		Random.Initialize(Seed);    // repeatable
	}
}

void ASurvivorAIController::Think()
{
	ASurvivorCharacter* Me = Cast<ASurvivorCharacter>(GetPawn());
	if (!Me)
	{
		return;
	}

	if (Me->IsDead())
	{
		CurrentTarget = nullptr;
		CurrentPickup = nullptr;
		StopMovement();
		SetBotState(EBotState::Explore);
		return;
	}

	const float Now = GetWorld()->GetTimeSeconds();

	//Busy healing: finish it before doing anything else ---
	if (State == EBotState::Heal)
	{
		if (Now - HealStartTime >= HealDuration)
		{
			Me->UseMedkit();
			SetBotState(EBotState::Explore);
		}
		else
		{
			return;   // can't move or shoot while healing
		}
	}

	//Perception: what can we see? 
	AEnemyCharacter* Nearest = nullptr;
	float NearestDistance = TNumericLimits<float>::Max();
	AEnemyCharacter* Target = ChooseTarget(Nearest, NearestDistance);

	// Reaction time starts whenever the target changes.
	if (Target != CurrentTarget.Get())
	{
		CurrentTarget = Target;
		TargetAcquiredTime = Now;
	}

	// Out of ammo is an emergency: head for the nearest ammo pickup even with enemies around
	// (otherwise the bot can never clear the enemies, and can never reach the ammo).
	APickup* UrgentAmmo = (Me->GetAmmo() <= 0) ? ChooseWantedPickup(true) : nullptr;

	// Otherwise, supplies are only fetched when nothing needs shooting.
	APickup* WantedPickup = UrgentAmmo ? UrgentAmmo : (Target ? nullptr : ChooseWantedPickup());

	//Decide state, in priority order: Heal > Retreat > Engage > Collect > Explore
	const bool bShouldHeal = Me->GetMedkits() > 0 && Me->GetHealthFraction() < HealThreshold.Evaluate(Skill);
	const float Retreat = RetreatDistance.Evaluate(Skill);
	const bool bEnemyTooClose = Nearest && Retreat > 0.f && NearestDistance < Retreat;
	const bool bOutOfAmmo = Me->GetAmmo() <= 0;

	if (bShouldHeal)
	{
		StopMovement();
		HealStartTime = Now;
		SetBotState(EBotState::Heal);
		return;
	}
	else if (UrgentAmmo)
	{
		SetBotState(EBotState::Collect);
	}
	else if (Nearest && (bEnemyTooClose || bOutOfAmmo))
	{
		SetBotState(EBotState::Retreat);
	}
	else if (Target)
	{
		SetBotState(EBotState::Engage);
	}
	else if (WantedPickup)
	{
		SetBotState(EBotState::Collect);
	}
	else
	{
		SetBotState(EBotState::Explore);
	}

	// Face the target while fighting; otherwise face where we walk.
	const bool bFighting = (State == EBotState::Engage || State == EBotState::Retreat);
	FaceTarget(bFighting ? Target : nullptr);

	//Act
	switch (State)
	{
	case EBotState::Retreat:
		// Keep heading to the same retreat point for a short while instead of re-planning every think.
		if (GetMoveStatus() == EPathFollowingStatus::Idle || Now - LastRetreatOrderTime >= RetreatReplanInterval)
		{
			MoveToSafety();
			LastRetreatOrderTime = Now;
		}
		ShootAt(Target);   // keeps shooting while backing away
		break;

	case EBotState::Engage:
		StopMovement();
		ShootAt(Target);
		break;

	case EBotState::Collect:
	{
		// Out of ammo with enemies close: skirt round them on the way to the ammo instead of walking through them.
		const bool bDetour = UrgentAmmo && Nearest && NearestDistance < UrgentAvoidRadius
			&& FVector::Dist2D(Me->GetActorLocation(), WantedPickup->GetActorLocation()) > 300.f;

		if (bDetour)
		{
			if (GetMoveStatus() == EPathFollowingStatus::Idle || Now - LastRetreatOrderTime >= RetreatReplanInterval)
			{
				const FVector Goal = WantedPickup->GetActorLocation();
				MoveToSafety(&Goal);
				LastRetreatOrderTime = Now;
			}
			CurrentPickup = WantedPickup;
		}
		else if (WantedPickup != CurrentPickup.Get() || GetMoveStatus() == EPathFollowingStatus::Idle)
		{
			// Walk to the pickup; walking into it collects it automatically.
			CurrentPickup = WantedPickup;
			MoveToActor(WantedPickup, 10.f);
		}
		break;
	}

	case EBotState::Explore:
		Wander();
		break;

	default:
		break;
	}
}

AEnemyCharacter* ASurvivorAIController::ChooseTarget(AEnemyCharacter*& OutNearest, float& OutNearestDistance) const
{
	OutNearest = nullptr;
	OutNearestDistance = TNumericLimits<float>::Max();

	const APawn* Me = GetPawn();
	if (!Me)
	{
		return nullptr;
	}

	const float Sight = SightRange.Evaluate(Skill);
	const float SpecialBonus = SpecialPriority.Evaluate(Skill);

	AEnemyCharacter* Best = nullptr;
	float BestScore = TNumericLimits<float>::Max();

	for (TActorIterator<AEnemyCharacter> It(GetWorld()); It; ++It)
	{
		AEnemyCharacter* Enemy = *It;
		if (!Enemy || Enemy->IsDead())
		{
			continue;
		}

		const float Distance = FVector::Dist2D(Me->GetActorLocation(), Enemy->GetActorLocation());
		if (Distance > Sight || !HasLineOfSight(Enemy))
		{
			continue;   // can't see it
		}

		if (Distance < OutNearestDistance)
		{
			OutNearestDistance = Distance;
			OutNearest = Enemy;
		}

		// Lower score = better target. Experts discount Special enemies so they get shot first.
		float Score = Distance;
		if (Enemy->GetEnemyType() == EEnemyType::Special)
		{
			Score -= SpecialBonus;
		}

		if (Score < BestScore)
		{
			BestScore = Score;
			Best = Enemy;
		}

		if (Enemy == CurrentTarget.Get())
		{
			Score -= TargetCommitment;
		}
	}
	return Best;
}

APickup* ASurvivorAIController::ChooseWantedPickup(bool bUrgentAmmoOnly) const
{
	const ASurvivorCharacter* Me = Cast<ASurvivorCharacter>(GetPawn());
	if (!Me)
	{
		return nullptr;
	}

	// What do we want right now? (skill-dependent supply management, or an out-of-ammo emergency)
	const bool bWantsAmmo = bUrgentAmmoOnly || Me->GetAmmoFraction() < AmmoPickupThreshold.Evaluate(Skill);
	const bool bWantsMedkit = !bUrgentAmmoOnly && Me->GetMedkits() < FMath::RoundToInt(MedkitsToCarry.Evaluate(Skill));
	if (!bWantsAmmo && !bWantsMedkit)
	{
		return nullptr;
	}

	const float Sight = SightRange.Evaluate(Skill);
	APickup* Best = nullptr;
	float BestScore = TNumericLimits<float>::Max();

	for (TActorIterator<APickup> It(GetWorld()); It; ++It)
	{
		APickup* Pickup = *It;
		if (!Pickup || Pickup->IsActorBeingDestroyed() || !Pickup->IsUsefulTo(Me))
		{
			continue;
		}

		const bool bWanted = (Pickup->GetPickupType() == EPickupType::Ammo && bWantsAmmo)
			|| (Pickup->GetPickupType() == EPickupType::Health && bWantsMedkit);
		if (!bWanted)
		{
			continue;
		}

		const bool bIsCurrent = (Pickup == CurrentPickup.Get());
		const float Distance = FVector::Dist2D(Me->GetActorLocation(), Pickup->GetActorLocation());

		// Normally a pickup must be visible (the current one is remembered behind cover).
		// In an out-of-ammo emergency the bot searches the whole arena.
		if (!bUrgentAmmoOnly && (Distance > Sight || (!bIsCurrent && !HasLineOfSight(Pickup))))
		{
			continue;
		}

		// Commitment: the current pickup counts as closer, so the bot doesn't flip-flop between equal options.
		const float Score = bIsCurrent ? Distance - TargetCommitment : Distance;
		if (Score < BestScore)
		{
			BestScore = Score;
			Best = Pickup;
		}
	}
	return Best;
}

bool ASurvivorAIController::HasLineOfSight(const AActor* Target) const
{
	const APawn* Me = GetPawn();
	if (!Me || !Target)
	{
		return false;
	}

	// Only walls and cover (WorldStatic) block sight.
	FCollisionObjectQueryParams Blockers;
	Blockers.AddObjectTypesToQuery(ECC_WorldStatic);

	FCollisionQueryParams Params(SCENE_QUERY_STAT(BotSight), false, Me);
	Params.AddIgnoredActor(Target);

	FHitResult Hit;
	return !GetWorld()->LineTraceSingleByObjectType(Hit, Me->GetActorLocation(), Target->GetActorLocation(), Blockers, Params);
}

void ASurvivorAIController::ShootAt(AEnemyCharacter* Target)
{
	ASurvivorCharacter* Me = Cast<ASurvivorCharacter>(GetPawn());
	if (!Me || !Target || !Me->CanFire())
	{
		return;
	}

	// Still reacting to this target?
	if (GetWorld()->GetTimeSeconds() - TargetAcquiredTime < ReactionTime.Evaluate(Skill))
	{
		return;
	}

	FVector ToTarget = Target->GetActorLocation() - Me->GetActorLocation();
	ToTarget.Z = 0.f;

	// Rotate the perfect aim direction by a normally distributed error angle.
	const float ErrorDegrees = SampleGaussian(AimErrorDegrees.Evaluate(Skill));
	const FVector AimDirection = ToTarget.GetSafeNormal().RotateAngleAxis(ErrorDegrees, FVector::UpVector);

	Me->FireWeapon(AimDirection);
}

void ASurvivorAIController::FaceTarget(const AActor* Target)
{
	ACharacter* Me = Cast<ACharacter>(GetPawn());
	if (!Me)
	{
		return;
	}

	UCharacterMovementComponent* Movement = Me->GetCharacterMovement();
	if (Target)
	{
		// Point the controller at the target; the movement component then turns the body
		// smoothly towards it every frame (at its RotationRate), even while walking backwards.
		FVector ToTarget = Target->GetActorLocation() - Me->GetActorLocation();
		ToTarget.Z = 0.f;
		if (!ToTarget.IsNearlyZero())
		{
			SetControlRotation(ToTarget.Rotation());
		}
		Movement->bOrientRotationToMovement = false;
		Movement->bUseControllerDesiredRotation = true;
	}
	else
	{
		// No target: face the direction we are walking.
		Movement->bUseControllerDesiredRotation = false;
		Movement->bOrientRotationToMovement = true;
	}
}

void ASurvivorAIController::MoveToSafety(const FVector* Goal)
{
	const APawn* Me = GetPawn();
	UNavigationSystemV1* NavSystem = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld());
	if (!Me || !NavSystem)
	{
		return;
	}

	const FVector MyLocation = Me->GetActorLocation();

	// 1) Gather nearby threats and build a "threat direction": the sum of directions to each enemy,
	//    weighted by 1/distance so that closer enemies matter more.
	TArray<FVector> ThreatLocations;
	FVector ThreatDirection = FVector::ZeroVector;

	for (TActorIterator<AEnemyCharacter> It(GetWorld()); It; ++It)
	{
		const AEnemyCharacter* Enemy = *It;
		if (!Enemy || Enemy->IsDead())
		{
			continue;
		}

		const FVector ToEnemy = Enemy->GetActorLocation() - MyLocation;
		const float Distance = ToEnemy.Size2D();
		if (Distance > ThreatRadius)
		{
			continue;
		}

		ThreatLocations.Add(Enemy->GetActorLocation());
		ThreatDirection += ToEnemy.GetSafeNormal2D() / FMath::Max(Distance, 100.f);
	}

	if (ThreatLocations.Num() == 0)
	{
		if (Goal)
		{
			MoveToLocation(*Goal, 20.f);   // nothing in the way: go straight to the goal
		}
		return;
	}

	FVector AwayDirection = -ThreatDirection.GetSafeNormal2D();
	if (AwayDirection.IsNearlyZero())
	{
		AwayDirection = -Me->GetActorForwardVector();
	}

	// Preferred direction: straight away from the threat - or, when heading for a goal,
	// towards the goal but bent away from the threat.
	FVector PreferredDirection = AwayDirection;
	float AlignmentWeight = 200.f;
	if (Goal)
	{
		const FVector ToGoal = (*Goal - MyLocation).GetSafeNormal2D();
		PreferredDirection = (ToGoal * 2.f + AwayDirection).GetSafeNormal2D();
		if (PreferredDirection.IsNearlyZero())
		{
			PreferredDirection = ToGoal;
		}
		AlignmentWeight = 600.f;   // making progress towards the goal matters more than maximum clearance
	}

	// 2) Try 8 directions around us. Score each reachable point by its clearance (distance to the
	//    closest enemy) plus a bonus for pointing in the preferred direction. Pick the best.
	FVector BestPoint = MyLocation;
	float BestScore = -TNumericLimits<float>::Max();
	bool bFoundPoint = false;

	for (int32 Index = 0; Index < 8; ++Index)
	{
		const FVector Direction = PreferredDirection.RotateAngleAxis(45.f * Index, FVector::UpVector);
		const FVector Candidate = MyLocation + Direction * RetreatStepDistance;

		FNavLocation PointOnNavmesh;
		if (!NavSystem->ProjectPointToNavigation(Candidate, PointOnNavmesh, FVector(50.f, 50.f, 200.f)))
		{
			continue;   // inside a wall/cover or outside the arena
		}

		float Clearance = TNumericLimits<float>::Max();
		for (const FVector& Threat : ThreatLocations)
		{
			Clearance = FMath::Min(Clearance, FVector::Dist2D(PointOnNavmesh.Location, Threat));
		}

		const float Alignment = FVector::DotProduct(Direction, PreferredDirection);   // 1 = preferred, -1 = opposite
		const float Score = Clearance + Alignment * AlignmentWeight;

		if (Score > BestScore)
		{
			BestScore = Score;
			BestPoint = PointOnNavmesh.Location;
			bFoundPoint = true;
		}
	}

	if (bFoundPoint)
	{
		MoveToLocation(BestPoint, 20.f);
	}
}

void ASurvivorAIController::Wander()
{
	if (GetMoveStatus() != EPathFollowingStatus::Idle)
	{
		return;   // still walking to the last wander point
	}

	const APawn* Me = GetPawn();
	UNavigationSystemV1* NavSystem = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld());
	if (!Me || !NavSystem)
	{
		return;
	}

	// Random nearby point (using our seeded stream), snapped onto the navmesh.
	const FVector Candidate = Me->GetActorLocation() + FVector(
		Random.FRandRange(-WanderRadius, WanderRadius),
		Random.FRandRange(-WanderRadius, WanderRadius),
		0.f);

	FNavLocation PointOnNavmesh;
	if (NavSystem->ProjectPointToNavigation(Candidate, PointOnNavmesh, FVector(200.f, 200.f, 200.f)))
	{
		MoveToLocation(PointOnNavmesh.Location, 50.f);
	}
	// If the point was off the navmesh (outside the arena), we simply try again next think.
}

void ASurvivorAIController::SetBotState(EBotState NewState)
{
	if (State != NewState)
	{
		State = NewState;

		// Entering Retreat: allow an immediate retreat move.
		if (NewState == EBotState::Retreat)
		{
			LastRetreatOrderTime = -1000.f;
		}

		ShowState();
	}
}

float ASurvivorAIController::SampleGaussian(float StdDev)
{
	if (StdDev <= 0.f)
	{
		return 0.f;
	}

	// Box-Muller transform: two uniform numbers in (0,1] -> one standard normal number.
	const float U1 = FMath::Max(Random.FRand(), KINDA_SMALL_NUMBER);
	const float U2 = Random.FRand();
	const float StandardNormal = FMath::Sqrt(-2.f * FMath::Loge(U1)) * FMath::Cos(2.f * PI * U2);
	return StandardNormal * StdDev;
}

void ASurvivorAIController::ShowSkillSummary() const
{
	if (!bShowStateOnScreen || !GEngine)
	{
		return;
	}

	GEngine->AddOnScreenDebugMessage(BotSkillMessageKey, 600.f, FColor::White,
		FString::Printf(TEXT("Bot skill %.2f -> aim error %.1f deg, reaction %.2fs, sight %.0fcm, retreat %.0fcm, heal below %.0f%%, special priority %.0fcm"),
			Skill,
			AimErrorDegrees.Evaluate(Skill),
			ReactionTime.Evaluate(Skill),
			SightRange.Evaluate(Skill),
			RetreatDistance.Evaluate(Skill),
			HealThreshold.Evaluate(Skill) * 100.f,
			SpecialPriority.Evaluate(Skill)));

	GEngine->AddOnScreenDebugMessage(BotSupplyMessageKey, 600.f, FColor::White,
		FString::Printf(TEXT("Supplies -> fetch ammo below %.0f%%, carry up to %d medkits"),
			AmmoPickupThreshold.Evaluate(Skill) * 100.f,
			FMath::RoundToInt(MedkitsToCarry.Evaluate(Skill))));
}

void ASurvivorAIController::ShowState() const
{
	if (!bShowStateOnScreen || !GEngine)
	{
		return;
	}

	GEngine->AddOnScreenDebugMessage(BotStateMessageKey, 600.f, FColor::Green,
		FString::Printf(TEXT("Bot state: %s"), *UEnum::GetDisplayValueAsText(State).ToString()));
}

void ASurvivorAIController::ResetForTrial(float NewSkill, int32 Seed)
{
	StopMovement();
	CurrentTarget = nullptr;
	CurrentPickup = nullptr;
	TargetAcquiredTime = 0.f;
	HealStartTime = 0.f;
	LastRetreatOrderTime = -1000.f;
	State = EBotState::Explore;

	SetRandomSeed(Seed);
	SetSkill(NewSkill);
}