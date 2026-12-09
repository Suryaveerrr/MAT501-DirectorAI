#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "IntensityModelComponent.generated.h"

class ASurvivorCharacter;

/* The four pacing phases of the target curve (as in Left 4 Dead's Director). */
UENUM(BlueprintType)
enum class EPacingPhase : uint8
{
	BuildUp UMETA(DisplayName = "Build Up"),
	Peak    UMETA(DisplayName = "Peak"),
	Fade    UMETA(DisplayName = "Fade"),
	Relax   UMETA(DisplayName = "Relax")
};

/* The designer's target intensity T(t): a repeating Build Up -> Peak -> Fade -> Relax cycle. */
USTRUCT(BlueprintType)
struct FPacingCurve
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Pacing", meta = (ClampMin = "1", Units = "s"))
	float BuildUpDuration = 40.f;

	UPROPERTY(EditAnywhere, Category = "Pacing", meta = (ClampMin = "1", Units = "s"))
	float PeakDuration = 10.f;

	UPROPERTY(EditAnywhere, Category = "Pacing", meta = (ClampMin = "1", Units = "s"))
	float FadeDuration = 15.f;

	UPROPERTY(EditAnywhere, Category = "Pacing", meta = (ClampMin = "1", Units = "s"))
	float RelaxDuration = 30.f;

	/* Target during Relax, and where Build Up starts. */
	UPROPERTY(EditAnywhere, Category = "Pacing", meta = (ClampMin = "0", ClampMax = "100"))
	float LowIntensity = 20.f;

	/* Target during Peak. */
	UPROPERTY(EditAnywhere, Category = "Pacing", meta = (ClampMin = "0", ClampMax = "100"))
	float PeakIntensity = 80.f;

	float GetCycleDuration() const { return BuildUpDuration + PeakDuration + FadeDuration + RelaxDuration; }

	/* Target intensity T(t) at Time seconds since the start of the trial, and the phase it falls in. */
	float Evaluate(float Time, EPacingPhase& OutPhase) const;
};

/* How much intensity each term has contributed (for analysis in the report). */
USTRUCT(BlueprintType)
struct FIntensityBreakdown
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Intensity") float FromDamage = 0.f;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Intensity") float FromProximity = 0.f;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Intensity") float FromKills = 0.f;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Intensity") float FromDeaths = 0.f;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Intensity") float RemovedByDecay = 0.f;
};

UCLASS(ClassGroup = (Director), meta = (BlueprintSpawnableComponent))
class DIRECTORAI_API UIntensityModelComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UIntensityModelComponent();

	/* Start listening to a survivor's damage / kill / death announcements. */
	void BindToSurvivor(ASurvivorCharacter* NewSurvivor);

	/* Advance the model by DeltaTime seconds (proximity term and decay). Called on a timer by the DirectorManager. */
	void UpdateIntensity(float DeltaTime);

	/* Back to zero (start of a trial). */
	void ResetIntensity();

	float GetIntensity() const { return Intensity; }
	int32 GetEnemiesNearby() const { return EnemiesNearby; }
	const FIntensityBreakdown& GetBreakdown() const { return Breakdown; }
	void SetProximityWeight(float Value) { ProximityWeight = FMath::Max(0.f, Value); }
	void SetDecayRate(float Value) { DecayRate = FMath::Max(0.f, Value); }
	float GetProximityWeight() const { return ProximityWeight; }
	float GetDecayRate() const { return DecayRate; }

protected:
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/* alpha: intensity added per point of damage taken. */
	UPROPERTY(EditAnywhere, Category = "Intensity|Weights", meta = (ClampMin = "0"))
	float DamageWeight = 1.f;

	/* beta: intensity added per second for each enemy within ProximityRadius. */
	UPROPERTY(EditAnywhere, Category = "Intensity|Weights", meta = (ClampMin = "0"))
	float ProximityWeight = 0.8f;

	/* gamma: intensity added for each kill within ProximityRadius. */
	UPROPERTY(EditAnywhere, Category = "Intensity|Weights", meta = (ClampMin = "0"))
	float KillWeight = 2.f;

	/* Intensity is set to this when the survivor dies. */
	UPROPERTY(EditAnywhere, Category = "Intensity|Weights", meta = (ClampMin = "0", ClampMax = "100"))
	float DeathIntensity = 100.f;

	/* r: radius used by the proximity and kill terms. */
	UPROPERTY(EditAnywhere, Category = "Intensity|Weights", meta = (ClampMin = "0", Units = "cm"))
	float ProximityRadius = 800.f;

	/* t_c: decay only starts after this long with no damage and no enemy within r. */
	UPROPERTY(EditAnywhere, Category = "Intensity|Decay", meta = (ClampMin = "0", Units = "s"))
	float CalmDelay = 3.f;

	/* lambda: exponential decay rate per second. Half-life = ln(2) / lambda (0.1 -> about 6.9 s). */
	UPROPERTY(EditAnywhere, Category = "Intensity|Decay", meta = (ClampMin = "0"))
	float DecayRate = 0.1f;

	UPROPERTY(EditAnywhere, Category = "Intensity", meta = (ClampMin = "1"))
	float MaxIntensity = 100.f;

	//Live state
	UPROPERTY(VisibleInstanceOnly, Category = "Intensity|State")
	float Intensity = 0.f;

	UPROPERTY(VisibleInstanceOnly, Category = "Intensity|State")
	int32 EnemiesNearby = 0;

	UPROPERTY(VisibleInstanceOnly, Category = "Intensity|State")
	FIntensityBreakdown Breakdown;

private:
	void HandleDamaged(ASurvivorCharacter* DamagedSurvivor, float Damage);
	void HandleKill(ASurvivorCharacter* KillerSurvivor, AActor* Victim);
	void HandleDied(ASurvivorCharacter* DeadSurvivor);
	void UnbindFromSurvivor();

	/* Adds to intensity (clamped) and returns how much was actually added. */
	float AddIntensity(float Amount);

	float Now() const;

	TWeakObjectPtr<ASurvivorCharacter> Survivor;
	FDelegateHandle DamagedHandle;
	FDelegateHandle KillHandle;
	FDelegateHandle DiedHandle;

	/* Last time something stressful happened (damage, kill, death, or an enemy within r). */
	float LastStressTime = -1000.f;

};