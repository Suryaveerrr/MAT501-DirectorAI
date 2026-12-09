#pragma once

#include "CoreMinimal.h"
#include "AIController.h"
#include "SurvivorAIController.generated.h"

class ASurvivorCharacter;
class AEnemyCharacter;
class APickup;

/* The bot's states, checked in priority order: Heal > Retreat > Engage > Collect > Explore. */
UENUM(BlueprintType)
enum class EBotState : uint8
{
	Explore UMETA(DisplayName = "Explore"),  // nothing to do: wander the arena
	Engage  UMETA(DisplayName = "Engage"),   // enemy in sight: stand and shoot
	Retreat UMETA(DisplayName = "Retreat"),  // enemy too close (or no ammo): back away while shooting
	Heal    UMETA(DisplayName = "Heal"),     // low health: stop and use a medkit
	Collect UMETA(DisplayName = "Collect")   // nothing to shoot and low on supplies: fetch a pickup
};

/* One bot setting expressed as a range. The value used is lerp(Novice, Expert, Skill). */
USTRUCT(BlueprintType)
struct FSkillRange
{
	GENERATED_BODY()

	FSkillRange() {}
	FSkillRange(float InNovice, float InExpert) : Novice(InNovice), Expert(InExpert) {}

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Skill")
	float Novice = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Skill")
	float Expert = 0.f;

	float Evaluate(float Skill) const { return FMath::Lerp(Novice, Expert, FMath::Clamp(Skill, 0.f, 1.f)); }
};

UCLASS()
class DIRECTORAI_API ASurvivorAIController : public AAIController
{
	GENERATED_BODY()

public:
	ASurvivorAIController();

	/* Sets the skill (0 = novice, 1 = expert). Used by the experiment harness later. */
	void SetSkill(float NewSkill);
	float GetSkill() const { return Skill; }

	/* Seeds the bot's random numbers (aim error, wandering) so a trial can be repeated. 0 = random each run. */
	void SetRandomSeed(int32 Seed);


	/* Clears targets, movement and state, then applies a new skill and seed (start of an experiment trial). */
	void ResetForTrial(float NewSkill, int32 Seed);

	EBotState GetBotState() const { return State; }

protected:
	virtual void OnPossess(APawn* InPawn) override;
	virtual void OnUnPossess() override;

	/* 0 = novice, 1 = expert. Read from the Survivor when the bot takes control. Can be changed live while playing. */
	UPROPERTY(EditAnywhere, Category = "Bot|Skill", meta = (ClampMin = "0", ClampMax = "1"))
	float Skill = 0.5f;

	/* Standard deviation of the random aim error per shot (degrees). */
	UPROPERTY(EditAnywhere, Category = "Bot|Skill")
	FSkillRange AimErrorDegrees = FSkillRange(12.f, 2.f);

	/* Delay between first seeing a new target and being able to shoot it (seconds). */
	UPROPERTY(EditAnywhere, Category = "Bot|Skill")
	FSkillRange ReactionTime = FSkillRange(0.6f, 0.15f);

	/* How far away enemies and pickups can be noticed (cm). */
	UPROPERTY(EditAnywhere, Category = "Bot|Skill")
	FSkillRange SightRange = FSkillRange(1500.f, 2500.f);

	/* Back away when an enemy is closer than this (cm). Novices only react when an enemy is almost touching them. */
	UPROPERTY(EditAnywhere, Category = "Bot|Skill")
	FSkillRange RetreatDistance = FSkillRange(200.f, 700.f);

	/* Use a medkit when health falls below this fraction (0-1). */
	UPROPERTY(EditAnywhere, Category = "Bot|Skill")
	FSkillRange HealThreshold = FSkillRange(0.15f, 0.5f);

	/* Distance "discount" given to Special enemies when choosing a target (cm). 0 = always shoot the nearest. */
	UPROPERTY(EditAnywhere, Category = "Bot|Skill")
	FSkillRange SpecialPriority = FSkillRange(0.f, 1000.f);

	/* Go and collect ammo when the ammo fraction falls below this (novices leave it late). */
	UPROPERTY(EditAnywhere, Category = "Bot|Skill")
	FSkillRange AmmoPickupThreshold = FSkillRange(0.25f, 0.7f);

	/* Collect health pickups until carrying this many medkits (novices only grab one when they have none). */
	UPROPERTY(EditAnywhere, Category = "Bot|Skill")
	FSkillRange MedkitsToCarry = FSkillRange(1.f, 3.f);

	/* How often the bot re-thinks (seconds). Must be smaller than the fastest reaction time. */
	UPROPERTY(EditAnywhere, Category = "Bot", meta = (ClampMin = "0.02", Units = "s"))
	float ThinkInterval = 0.1f;

	/* Time spent standing still to use a medkit. */
	UPROPERTY(EditAnywhere, Category = "Bot", meta = (ClampMin = "0", Units = "s"))
	float HealDuration = 1.f;

	/* How far each wander move goes. */
	UPROPERTY(EditAnywhere, Category = "Bot", meta = (ClampMin = "100", Units = "cm"))
	float WanderRadius = 1500.f;

	/* How far each retreat move goes. */
	UPROPERTY(EditAnywhere, Category = "Bot", meta = (ClampMin = "100", Units = "cm"))
	float RetreatStepDistance = 600.f;

	/* While retreating, keep heading to the same point for at least this long before choosing a new one (smooth movement). */
	UPROPERTY(EditAnywhere, Category = "Bot", meta = (ClampMin = "0.1", Units = "s"))
	float RetreatReplanInterval = 0.5f;

	/* Enemies within this distance are considered when choosing where to retreat to (cm). */
	UPROPERTY(EditAnywhere, Category = "Bot", meta = (ClampMin = "100", Units = "cm"))
	float ThreatRadius = 1200.f;

	UPROPERTY(EditAnywhere, Category = "Bot", meta = (ClampMin = "0", Units = "cm"))
	float TargetCommitment = 300.f;

	UPROPERTY(EditAnywhere, Category = "Bot", meta = (ClampMin = "0", Units = "cm"))
	float UrgentAvoidRadius = 500.f;

	/* Seed for the bot's random numbers. 0 = different every run. */
	UPROPERTY(EditAnywhere, Category = "Bot")
	int32 RandomSeed = 0;

	UPROPERTY(EditAnywhere, Category = "Bot|Debug")
	bool bShowStateOnScreen = true;

	/* Current state (visible while playing). */
	UPROPERTY(VisibleInstanceOnly, Category = "Bot|State")
	EBotState State = EBotState::Explore;

private:
	/* Runs every ThinkInterval: picks the state (by priority) and acts on it. */
	void Think();

	/* Chooses the enemy to shoot (lowest score = distance - special bonus) and reports the nearest visible enemy. */
	AEnemyCharacter* ChooseTarget(AEnemyCharacter*& OutNearest, float& OutNearestDistance) const;

	/* Nearest visible pickup the bot currently wants (based on its skill), or nullptr. */
	APickup* ChooseWantedPickup(bool bUrgentAmmoOnly = false) const;

	/* True if no wall or cover block is between the bot and the target. */
	bool HasLineOfSight(const AActor* Target) const;

	/* Fires at the target with skill-based aim error, once the reaction time has passed. */
	void ShootAt(AEnemyCharacter* Target);

	/* Turns smoothly to face the target while fighting; with no target, faces the direction of movement. */
	void FaceTarget(const AActor* Target);

	/* Retreat: try 8 directions and move to the reachable point with the most clearance from nearby enemies. */
	void MoveToSafety(const FVector* Goal = nullptr);

	void Wander();
	void SetBotState(EBotState NewState);

	/* Normally distributed random number with mean 0 and the given standard deviation (Box-Muller). */
	float SampleGaussian(float StdDev);

	void ShowSkillSummary() const;
	void ShowState() const;

	TWeakObjectPtr<AEnemyCharacter> CurrentTarget;
	TWeakObjectPtr<APickup> CurrentPickup;
	float TargetAcquiredTime = 0.f;
	float HealStartTime = 0.f;
	float LastRetreatOrderTime = -1000.f;
	FRandomStream Random;
	FTimerHandle ThinkTimer;
};