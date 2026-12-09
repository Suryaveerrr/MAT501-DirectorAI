#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "SurvivorCharacter.generated.h"

class ASurvivorCharacter;
class UStaticMeshComponent;
class UMaterialInterface;

DECLARE_MULTICAST_DELEGATE_TwoParams(FOnSurvivorDamaged, ASurvivorCharacter* /*Survivor*/, float /*Damage*/);
DECLARE_MULTICAST_DELEGATE_TwoParams(FOnSurvivorKill, ASurvivorCharacter* /*Survivor*/, AActor* /*Victim*/);
DECLARE_MULTICAST_DELEGATE_OneParam(FOnSurvivorDied, ASurvivorCharacter* /*Survivor*/);

/* Statistics collected over a trial (they survive respawns). Used for bot calibration and results. */
USTRUCT(BlueprintType)
struct FSurvivorStats
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Stats") int32 ShotsFired = 0;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Stats") int32 ShotsHit = 0;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Stats") int32 Kills = 0;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Stats") float DamageTaken = 0.f;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Stats") int32 Deaths = 0;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Stats") int32 MedkitsUsed = 0;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Stats") int32 PickupsCollected = 0;
};

UCLASS()
class DIRECTORAI_API ASurvivorCharacter : public ACharacter
{
	GENERATED_BODY()

public:
	ASurvivorCharacter();

	virtual void OnConstruction(const FTransform& Transform) override;
	virtual float TakeDamage(float DamageAmount, struct FDamageEvent const& DamageEvent, AController* EventInstigator, AActor* DamageCauser) override;

	/* True if alive, has ammo and the fire cooldown has passed. */
	bool CanFire() const;

	/* Fires one hitscan shot along AimDirection (flattened to horizontal). Returns true if a shot was fired. */
	bool FireWeapon(const FVector& AimDirection);

	/* Uses one medkit if available and not at full health. Returns true if healed. */
	bool UseMedkit();

	void AddAmmo(int32 Amount);
	void AddMedkits(int32 Amount);

	/* Clears statistics (called at the start of each experiment trial). */
	void ResetStats() { Stats = FSurvivorStats(); }

	float GetHealth() const { return Health; }
	float GetMaxHealth() const { return MaxHealth; }
	float GetHealthFraction() const { return MaxHealth > 0.f ? Health / MaxHealth : 0.f; }
	int32 GetAmmo() const { return Ammo; }
	int32 GetMaxAmmo() const { return MaxAmmo; }
	float GetAmmoFraction() const { return MaxAmmo > 0 ? float(Ammo) / float(MaxAmmo) : 0.f; }
	int32 GetMedkits() const { return Medkits; }
	float GetWeaponRange() const { return WeaponRange; }
	bool IsDead() const { return bIsDead; }
	const FSurvivorStats& GetStats() const { return Stats; }
	float GetBotSkill() const { return BotSkill; }
	void SetBotSkill(float NewSkill) { BotSkill = FMath::Clamp(NewSkill, 0.f, 1.f); }

	/** Puts the survivor back at the start, fully healed and re-armed, with statistics cleared (start of an experiment trial). */
	void ResetForTrial();
	int32 GetMaxMedkits() const { return MaxMedkits; }

	/* Called by a pickup when this survivor collects it. */
	void OnPickupCollected() { ++Stats.PickupsCollected; ShowStatus(); }

	/* Announcements the Director listens to. */
	FOnSurvivorDamaged OnDamaged;
	FOnSurvivorKill OnKill;
	FOnSurvivorDied OnDied;

protected:
	virtual void BeginPlay() override;

	//Bot
	/* Skill level for the bot controlling this survivor (0 = novice, 1 = expert). */
	UPROPERTY(EditAnywhere, Category = "Survivor|Bot", meta = (ClampMin = "0", ClampMax = "1"))
	float BotSkill = 0.5f;

	//Health 
	UPROPERTY(EditAnywhere, Category = "Survivor|Health", meta = (ClampMin = "1"))
	float MaxHealth = 100.f;

	UPROPERTY(EditAnywhere, Category = "Survivor|Health", meta = (ClampMin = "0"))
	float MedkitHealAmount = 50.f;

	UPROPERTY(EditAnywhere, Category = "Survivor|Health", meta = (ClampMin = "0"))
	int32 StartingMedkits = 1;

	UPROPERTY(EditAnywhere, Category = "Survivor|Health", meta = (ClampMin = "0"))
	int32 MaxMedkits = 3;

	/* Respawn after death so every trial lasts the same length (deaths are counted instead). */
	UPROPERTY(EditAnywhere, Category = "Survivor|Health")
	bool bAutoRespawn = true;

	UPROPERTY(EditAnywhere, Category = "Survivor|Health", meta = (ClampMin = "0.1", Units = "s"))
	float RespawnDelay = 3.f;

	/* On respawn, choose the reachable spot (start point or 8 points around it at this distance) furthest from enemies. */
	UPROPERTY(EditAnywhere, Category = "Survivor|Health", meta = (ClampMin = "0", Units = "cm"))
	float RespawnSearchRadius = 1500.f;

	//Weapon
	UPROPERTY(EditAnywhere, Category = "Survivor|Weapon", meta = (ClampMin = "1"))
	int32 MaxAmmo = 150;

	UPROPERTY(EditAnywhere, Category = "Survivor|Weapon", meta = (ClampMin = "0"))
	int32 StartingAmmo = 150;

	UPROPERTY(EditAnywhere, Category = "Survivor|Weapon", meta = (ClampMin = "0"))
	float WeaponDamage = 15.f;

	UPROPERTY(EditAnywhere, Category = "Survivor|Weapon", meta = (ClampMin = "100", Units = "cm"))
	float WeaponRange = 2500.f;

	/* fire rate */
	UPROPERTY(EditAnywhere, Category = "Survivor|Weapon", meta = (ClampMin = "0.05", Units = "s"))
	float FireInterval = 0.2f;

	//Debug 
	/* Draw each shot as a line (yellow = hit an enemy, white = miss). */
	UPROPERTY(EditAnywhere, Category = "Survivor|Debug")
	bool bDrawShots = true;

	/* Show health/ammo/medkits as on-screen text (temporary, until the HUD exists). */
	UPROPERTY(EditAnywhere, Category = "Survivor|Debug")
	bool bShowStatusOnScreen = true;

	//Components 
	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UStaticMeshComponent> Body;

	/* Small box showing which way the survivor is facing/aiming. */
	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UStaticMeshComponent> Gun;

	//Live state
	UPROPERTY(VisibleInstanceOnly, Category = "Survivor|State")
	float Health = 0.f;

	UPROPERTY(VisibleInstanceOnly, Category = "Survivor|State")
	int32 Ammo = 0;

	UPROPERTY(VisibleInstanceOnly, Category = "Survivor|State")
	int32 Medkits = 0;

	UPROPERTY(VisibleInstanceOnly, Category = "Survivor|State")
	FSurvivorStats Stats;

private:
	void Die();
	void Respawn();
	FVector FindSafeRespawnLocation() const;
	void ApplyColours();
	void ShowStatus() const;


	UPROPERTY()
	TObjectPtr<UMaterialInterface> ShapeMaterial;

	bool bIsDead = false;
	float LastFireTime = -1000.f;
	FTransform SpawnTransform;
	FTimerHandle RespawnTimer;
};
