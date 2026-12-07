#include "DirectorPolicyComponent.h"

namespace
{
	/** Short names for the on-screen decision path. */
	const TCHAR* FeatureShortName(EDTFeature Feature)
	{
		switch (Feature)
		{
		case EDTFeature::IntensityError:       return TEXT("Error");
		case EDTFeature::Intensity:            return TEXT("Intensity");
		case EDTFeature::TargetIntensity:      return TEXT("Target");
		case EDTFeature::PacingPhase:          return TEXT("Phase");
		case EDTFeature::SurvivorHealth:       return TEXT("Health");
		case EDTFeature::SurvivorAmmo:         return TEXT("Ammo");
		case EDTFeature::SurvivorMedkits:      return TEXT("Medkits");
		case EDTFeature::EnemiesAlive:         return TEXT("Enemies");
		case EDTFeature::PickupsAlive:         return TEXT("Pickups");
		case EDTFeature::TimeSinceLastSpawn:   return TEXT("SinceSpawn");
		case EDTFeature::TimeSinceLastSpecial: return TEXT("SinceSpecial");
		default:                               return TEXT("?");
		}
	}
}

//Context

float FDirectorContext::GetFeature(EDTFeature Feature) const
{
	switch (Feature)
	{
	case EDTFeature::IntensityError:       return IntensityError;
	case EDTFeature::Intensity:            return Intensity;
	case EDTFeature::TargetIntensity:      return TargetIntensity;
	case EDTFeature::PacingPhase:          return static_cast<float>(static_cast<uint8>(Phase));
	case EDTFeature::SurvivorHealth:       return SurvivorHealth;
	case EDTFeature::SurvivorAmmo:         return SurvivorAmmo;
	case EDTFeature::SurvivorMedkits:      return static_cast<float>(SurvivorMedkits);
	case EDTFeature::EnemiesAlive:         return static_cast<float>(EnemiesAlive);
	case EDTFeature::PickupsAlive:         return static_cast<float>(PickupsAlive);
	case EDTFeature::TimeSinceLastSpawn:   return TimeSinceLastSpawn;
	case EDTFeature::TimeSinceLastSpecial: return TimeSinceLastSpecial;
	default:                               return 0.f;
	}
}

//Base policy 

UDirectorPolicyComponent::UDirectorPolicyComponent()
{
	PrimaryComponentTick.bCanEverTick = false;   // the DirectorManager asks for decisions on a timer
}

EDirectorAction UDirectorPolicyComponent::Decide(const FDirectorContext& Context, FRandomStream& Random, FString& OutExplanation)
{
	OutExplanation = TEXT("No policy");
	return EDirectorAction::None;
}

//Decision tree

UDecisionTreeDirectorComponent::UDecisionTreeDirectorComponent()
{
	BuildDefaultTree();
}

void UDecisionTreeDirectorComponent::BuildDefaultTree()
{
	Nodes.Reset();
	RootIndex = 0;

	// Questions: value < threshold -> IfLess, otherwise -> IfGreaterOrEqual
	Nodes.Add(FDTNode::MakeQuestion(TEXT("0: Phase < 2 (Build Up or Peak)"), EDTFeature::PacingPhase, 2.f, 1, 6));
	Nodes.Add(FDTNode::MakeQuestion(TEXT("1: Time since spawn < 4 s"), EDTFeature::TimeSinceLastSpawn, 4.f, 12, 2));
	Nodes.Add(FDTNode::MakeQuestion(TEXT("2: Error < 10 (at or above target)"), EDTFeature::IntensityError, 10.f, 12, 3));
	Nodes.Add(FDTNode::MakeQuestion(TEXT("3: Error < 30 (a little below)"), EDTFeature::IntensityError, 30.f, 4, 5));
	Nodes.Add(FDTNode::MakeQuestion(TEXT("4: Time since special < 30 s"), EDTFeature::TimeSinceLastSpecial, 30.f, 13, 14));
	Nodes.Add(FDTNode::MakeQuestion(TEXT("5: Enemies alive < 20"), EDTFeature::EnemiesAlive, 20.f, 15, 13));
	Nodes.Add(FDTNode::MakeQuestion(TEXT("6: Pickups waiting < 1"), EDTFeature::PickupsAlive, 1.f, 7, 10));
	Nodes.Add(FDTNode::MakeQuestion(TEXT("7: Medkits < 1"), EDTFeature::SurvivorMedkits, 1.f, 8, 9));
	Nodes.Add(FDTNode::MakeQuestion(TEXT("8: Health < 60%"), EDTFeature::SurvivorHealth, 0.6f, 16, 9));
	Nodes.Add(FDTNode::MakeQuestion(TEXT("9: Ammo < 30%"), EDTFeature::SurvivorAmmo, 0.3f, 17, 10));
	Nodes.Add(FDTNode::MakeQuestion(TEXT("10: Error < 15 (near relax target)"), EDTFeature::IntensityError, 15.f, 12, 11));
	Nodes.Add(FDTNode::MakeQuestion(TEXT("11: Time since spawn < 8 s"), EDTFeature::TimeSinceLastSpawn, 8.f, 12, 13));

	// Leaves (actions)
	Nodes.Add(FDTNode::MakeLeaf(TEXT("12: Do nothing"), EDirectorAction::None));
	Nodes.Add(FDTNode::MakeLeaf(TEXT("13: Spawn small group"), EDirectorAction::SpawnSmallGroup));
	Nodes.Add(FDTNode::MakeLeaf(TEXT("14: Spawn special"), EDirectorAction::SpawnSpecial));
	Nodes.Add(FDTNode::MakeLeaf(TEXT("15: Spawn horde"), EDirectorAction::SpawnHorde));
	Nodes.Add(FDTNode::MakeLeaf(TEXT("16: Drop health"), EDirectorAction::DropHealth));
	Nodes.Add(FDTNode::MakeLeaf(TEXT("17: Drop ammo"), EDirectorAction::DropAmmo));

	NodeVisitCounts.Init(0, Nodes.Num());
}

void UDecisionTreeDirectorComponent::ResetPolicy()
{
	NodeVisitCounts.Init(0, Nodes.Num());
}

EDirectorAction UDecisionTreeDirectorComponent::Decide(const FDirectorContext& Context, FRandomStream& Random, FString& OutExplanation)
{
	if (NodeVisitCounts.Num() != Nodes.Num())
	{
		NodeVisitCounts.Init(0, Nodes.Num());
	}

	TArray<FString> Path;
	int32 Index = RootIndex;

	// Walk from the root to a leaf. The step limit protects against a badly edited tree that loops.
	for (int32 Step = 0; Step <= Nodes.Num(); ++Step)
	{
		if (!Nodes.IsValidIndex(Index))
		{
			OutExplanation = FString::Printf(TEXT("Invalid node index %d - check the tree"), Index);
			return EDirectorAction::None;
		}

		++NodeVisitCounts[Index];
		const FDTNode& Node = Nodes[Index];

		if (Node.bIsLeaf)
		{
			Path.Add(UEnum::GetDisplayValueAsText(Node.Action).ToString());
			OutExplanation = FString::Join(Path, TEXT(" -> "));
			return Node.Action;
		}

		const float Value = Context.GetFeature(Node.Feature);
		const bool bLess = Value < Node.Threshold;
		Path.Add(FString::Printf(TEXT("%s %.1f %s %.1f"),
			FeatureShortName(Node.Feature), Value, bLess ? TEXT("<") : TEXT(">="), Node.Threshold));

		Index = bLess ? Node.IfLess : Node.IfGreaterOrEqual;
	}

	OutExplanation = TEXT("Tree contains a loop - check the node indices");
	return EDirectorAction::None;
}

//Fixed schedule (baseline)

UFixedScheduleDirectorComponent::UFixedScheduleDirectorComponent()
{
	// 10 steps x 5 s = a 50 s cycle: 4 small groups, 1 horde, 1 special, 1 health, 1 ammo.
	Schedule = {
		EDirectorAction::SpawnSmallGroup,
		EDirectorAction::SpawnSmallGroup,
		EDirectorAction::DropAmmo,
		EDirectorAction::SpawnHorde,
		EDirectorAction::SpawnSmallGroup,
		EDirectorAction::DropHealth,
		EDirectorAction::SpawnSpecial,
		EDirectorAction::SpawnSmallGroup,
		EDirectorAction::None,
		EDirectorAction::None
	};
}

void UFixedScheduleDirectorComponent::ResetPolicy()
{
	StepIndex = 0;
	NextStepTime = StepInterval;
}

EDirectorAction UFixedScheduleDirectorComponent::Decide(const FDirectorContext& Context, FRandomStream& Random, FString& OutExplanation)
{
	if (Schedule.Num() == 0)
	{
		OutExplanation = TEXT("Empty schedule");
		return EDirectorAction::None;
	}

	if (Context.TrialTime < NextStepTime)
	{
		OutExplanation = FString::Printf(TEXT("Waiting for next step at %.0fs"), NextStepTime);
		return EDirectorAction::None;
	}

	const int32 Step = StepIndex % Schedule.Num();
	const EDirectorAction Action = Schedule[Step];
	OutExplanation = FString::Printf(TEXT("Schedule step %d (t=%.0fs) -> %s"),
		Step, NextStepTime, *UEnum::GetDisplayValueAsText(Action).ToString());

	++StepIndex;
	NextStepTime += StepInterval;
	return Action;
}

//Random (baseline)

EDirectorAction URandomDirectorComponent::Decide(const FDirectorContext& Context, FRandomStream& Random, FString& OutExplanation)
{
	struct FOption
	{
		float Chance;
		EDirectorAction Action;
	};

	const FOption Options[] =
	{
		{ SmallGroupChance, EDirectorAction::SpawnSmallGroup },
		{ HordeChance,      EDirectorAction::SpawnHorde },
		{ SpecialChance,    EDirectorAction::SpawnSpecial },
		{ HealthDropChance, EDirectorAction::DropHealth },
		{ AmmoDropChance,   EDirectorAction::DropAmmo }
	};

	// One roll in [0,1); walk the cumulative chances to see which action (if any) it lands on.
	const float Roll = Random.FRand();
	float Cumulative = 0.f;
	for (const FOption& Option : Options)
	{
		Cumulative += Option.Chance;
		if (Roll < Cumulative)
		{
			OutExplanation = FString::Printf(TEXT("Roll %.3f < %.3f -> %s"),
				Roll, Cumulative, *UEnum::GetDisplayValueAsText(Option.Action).ToString());
			return Option.Action;
		}
	}

	OutExplanation = FString::Printf(TEXT("Roll %.3f -> nothing"), Roll);
	return EDirectorAction::None;
}