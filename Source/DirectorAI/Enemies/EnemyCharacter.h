#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "EnemyCharacter.generated.h"


class UStaticMeshComponent;
class UMaterialInterface;
class AEnemyCharacter;

/** The two kinds of enemy the Director can spawn. */
UENUM(BlueprintType)
enum class EEnemyType : uint8
{
	Common  UMETA(DisplayName = "Common"),   // weak and fast, spawned in groups (the horde)
	Special UMETA(DisplayName = "Special")   // slow, tough and dangerous, spawned rarely (like L4D's Tank)
};

/** Tunable stats for one enemy type. Editable in the editor so they can be varied in experiments. */
USTRUCT(BlueprintType)
struct FEnemyStats
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Enemy", meta = (ClampMin = "1"))
	float MaxHealth = 30.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Enemy", meta = (ClampMin = "0", Units = "cm/s"))
	float MoveSpeed = 450.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Enemy", meta = (ClampMin = "0"))
	float AttackDamage = 5.f;

	/** Distance (centre to centre) at which the enemy can hit its target. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Enemy", meta = (ClampMin = "0", Units = "cm"))
	float AttackRange = 150.f;

	/** Minimum time between two attacks. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Enemy", meta = (ClampMin = "0.1", Units = "s"))
	float AttackCooldown = 1.f;

	/** Size multiplier for the whole enemy (body and collision). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Enemy", meta = (ClampMin = "0.5", ClampMax = "3"))
	float BodyScale = 1.f;

	/** Body colour, so enemy types are easy to tell apart in the demo. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Enemy")
	FLinearColor Colour = FLinearColor::Red;
};

/** Announced when an enemy dies. The Director will listen to this (kills near the player raise intensity). */
DECLARE_MULTICAST_DELEGATE_OneParam(FOnEnemyDied, AEnemyCharacter* /*DeadEnemy*/);

UCLASS()
class DIRECTORAI_API AEnemyCharacter : public ACharacter
{
	GENERATED_BODY()

public:
	AEnemyCharacter();

	/** Runs in the editor whenever the enemy is placed or edited, and when it is spawned. Applies type visuals and stats. */
	virtual void OnConstruction(const FTransform& Transform) override;

	/** Unreal's standard damage entry point. Reduces health and kills the enemy at zero. */
	virtual float TakeDamage(float DamageAmount, struct FDamageEvent const& DamageEvent, AController* EventInstigator, AActor* DamageCauser) override;

	/** Changes the enemy type and re-applies its stats. Used by the spawner. */
	void SetEnemyType(EEnemyType NewType);

	EEnemyType GetEnemyType() const { return EnemyType; }
	const FEnemyStats& GetStats() const { return EnemyType == EEnemyType::Special ? SpecialStats : CommonStats; }
	float GetHealth() const { return Health; }
	bool IsDead() const { return bIsDead; }

	/** Broadcast when this enemy dies. */
	FOnEnemyDied OnEnemyDied;

protected:
	virtual void BeginPlay() override;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Enemy")
	EEnemyType EnemyType = EEnemyType::Common;

	UPROPERTY(EditAnywhere, Category = "Enemy|Stats")
	FEnemyStats CommonStats;

	UPROPERTY(EditAnywhere, Category = "Enemy|Stats")
	FEnemyStats SpecialStats;

	/** Simple cylinder used as the visible body (grey-box style). */
	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UStaticMeshComponent> Body;

	/** Current health. Visible on placed instances for debugging. */
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "Enemy")
	float Health = 0.f;

private:
	/** Applies speed, size and colour for the current type. */
	void ApplyTypeSettings();

	void Die();

	UPROPERTY()
	TObjectPtr<UMaterialInterface> BodyMaterial;

	bool bIsDead = false;
};
