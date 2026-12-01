#pragma once

#include "CoreMinimal.h"
#include "DetourCrowdAIController.h"
#include "EnemyAIController.generated.h"

UCLASS()
class DIRECTORAI_API AEnemyAIController : public ADetourCrowdAIController
{
	GENERATED_BODY()

public:
	AEnemyAIController(const FObjectInitializer& ObjectInitializer);

protected:
	virtual void OnPossess(APawn* InPawn) override;
	virtual void OnUnPossess() override;

	/** How often the enemy re-evaluates what to do. A timer instead of Tick keeps it cheap. */
	UPROPERTY(EditAnywhere, Category = "Enemy AI", meta = (ClampMin = "0.05", Units = "s"))
	float ThinkInterval = 0.25f;

	/** How strongly enemies push apart from each other in a crowd (higher = more spread out). */
	UPROPERTY(EditAnywhere, Category = "Enemy AI|Crowd", meta = (ClampMin = "0"))
	float CrowdSeparationWeight = 3.f;

	/** Print a message on screen whenever this enemy lands a hit (useful while testing). */
	UPROPERTY(EditAnywhere, Category = "Enemy AI")
	bool bShowDebugMessages = true;

private:
	/** Called every ThinkInterval: chase the target, or attack if in range. */
	void Think();

	/** Who this enemy is hunting (the nearest living survivor). */
	AActor* FindTarget() const;

	/** Deal damage if the attack cooldown has passed. */
	void TryAttack(AActor* Target);

	FTimerHandle ThinkTimer;
	float LastAttackTime = -1000.f;
};