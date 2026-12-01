// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "AIController.h"
#include "EnemyAIController.generated.h"

UCLASS()
class DIRECTORAI_API AEnemyAIController : public AAIController
{
	GENERATED_BODY()

public:
	AEnemyAIController();

protected:
	virtual void OnPossess(APawn* InPawn) override;
	virtual void OnUnPossess() override;

	/** How often the enemy re-evaluates what to do. A timer instead of Tick keeps it cheap. */
	UPROPERTY(EditAnywhere, Category = "Enemy AI", meta = (ClampMin = "0.05", Units = "s"))
	float ThinkInterval = 0.25f;

	/** Print a message on screen whenever this enemy lands a hit (useful while testing). */
	UPROPERTY(EditAnywhere, Category = "Enemy AI")
	bool bShowDebugMessages = true;

private:
	/** Called every ThinkInterval: chase the target, or attack if in range. */
	void Think();

	/** Who this enemy is hunting. */
	AActor* FindTarget() const;

	/** Deal damage if the attack cooldown has passed. */
	void TryAttack(AActor* Target);

	FTimerHandle ThinkTimer;
	float LastAttackTime = -1000.f;
};