#include "IntensityModelComponent.h"
#include "SurvivorCharacter.h"
#include "EnemyCharacter.h"
#include "EngineUtils.h"
#include "Engine/World.h"

//Pacing curve 

float FPacingCurve::Evaluate(float Time, EPacingPhase& OutPhase) const
{
	const float Cycle = GetCycleDuration();
	float T = (Cycle > 0.f) ? FMath::Fmod(FMath::Max(Time, 0.f), Cycle) : 0.f;

	if (T < BuildUpDuration)
	{
		OutPhase = EPacingPhase::BuildUp;
		return FMath::Lerp(LowIntensity, PeakIntensity, T / BuildUpDuration);   //linear ramp up
	}
	T -= BuildUpDuration;

	if (T < PeakDuration)
	{
		OutPhase = EPacingPhase::Peak;
		return PeakIntensity;                                                  //hold high
	}
	T -= PeakDuration;

	if (T < FadeDuration)
	{
		OutPhase = EPacingPhase::Fade;
		return FMath::Lerp(PeakIntensity, LowIntensity, T / FadeDuration);     //linear ramp down
	}

	OutPhase = EPacingPhase::Relax;
	return LowIntensity;                                                       //hold low
}

//Intensity model 

UIntensityModelComponent::UIntensityModelComponent()
{
	PrimaryComponentTick.bCanEverTick = false;   //updated on the DirectorManager's timer instead
}

float UIntensityModelComponent::Now() const
{
	return GetWorld() ? GetWorld()->GetTimeSeconds() : 0.f;
}

void UIntensityModelComponent::BindToSurvivor(ASurvivorCharacter* NewSurvivor)
{
	if (NewSurvivor == Survivor.Get())
	{
		return;   //already listening to this survivor
	}

	UnbindFromSurvivor();
	Survivor = NewSurvivor;

	if (NewSurvivor)
	{
		DamagedHandle = NewSurvivor->OnDamaged.AddUObject(this, &UIntensityModelComponent::HandleDamaged);
		KillHandle = NewSurvivor->OnKill.AddUObject(this, &UIntensityModelComponent::HandleKill);
		DiedHandle = NewSurvivor->OnDied.AddUObject(this, &UIntensityModelComponent::HandleDied);
	}
}

void UIntensityModelComponent::UnbindFromSurvivor()
{
	if (ASurvivorCharacter* Old = Survivor.Get())
	{
		Old->OnDamaged.Remove(DamagedHandle);
		Old->OnKill.Remove(KillHandle);
		Old->OnDied.Remove(DiedHandle);
	}
	Survivor = nullptr;
}

void UIntensityModelComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	UnbindFromSurvivor();
	Super::EndPlay(EndPlayReason);
}

void UIntensityModelComponent::ResetIntensity()
{
	Intensity = 0.f;
	EnemiesNearby = 0;
	Breakdown = FIntensityBreakdown();
	LastStressTime = -1000.f;
}

float UIntensityModelComponent::AddIntensity(float Amount)
{
	const float Before = Intensity;
	Intensity = FMath::Clamp(Intensity + Amount, 0.f, MaxIntensity);
	return Intensity - Before;
}

void UIntensityModelComponent::UpdateIntensity(float DeltaTime)
{
	const ASurvivorCharacter* S = Survivor.Get();

	//Proximity term: beta * n * dt
	EnemiesNearby = 0;
	if (S && !S->IsDead())
	{
		for (TActorIterator<AEnemyCharacter> It(GetWorld()); It; ++It)
		{
			if (*It && !It->IsDead()
				&& FVector::Dist2D(S->GetActorLocation(), It->GetActorLocation()) <= ProximityRadius)
			{
				++EnemiesNearby;
			}
		}

		if (EnemiesNearby > 0)
		{
			Breakdown.FromProximity += AddIntensity(ProximityWeight * EnemiesNearby * DeltaTime);
			LastStressTime = Now();
		}
	}

	//Decay: I = I * exp(-lambda * dt), only once things have been calm for t_c seconds 
	if (Now() - LastStressTime >= CalmDelay && Intensity > 0.f)
	{
		const float Before = Intensity;
		Intensity *= FMath::Exp(-DecayRate * DeltaTime);
		Breakdown.RemovedByDecay += Before - Intensity;
	}
}

void UIntensityModelComponent::HandleDamaged(ASurvivorCharacter* DamagedSurvivor, float Damage)
{
	//Damage term: alpha * damage
	Breakdown.FromDamage += AddIntensity(DamageWeight * Damage);
	LastStressTime = Now();
}

void UIntensityModelComponent::HandleKill(ASurvivorCharacter* KillerSurvivor, AActor* Victim)
{
	//Kill term: gamma, only for close-range kills
	if (KillerSurvivor && Victim
		&& FVector::Dist2D(KillerSurvivor->GetActorLocation(), Victim->GetActorLocation()) <= ProximityRadius)
	{
		Breakdown.FromKills += AddIntensity(KillWeight);
		LastStressTime = Now();
	}
}

void UIntensityModelComponent::HandleDied(ASurvivorCharacter* DeadSurvivor)
{
	//Death: jump to the death intensity (never lowers it)
	const float Before = Intensity;
	Intensity = FMath::Clamp(FMath::Max(Intensity, DeathIntensity), 0.f, MaxIntensity);
	Breakdown.FromDeaths += Intensity - Before;
	LastStressTime = Now();
}