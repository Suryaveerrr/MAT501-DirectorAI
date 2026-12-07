#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "IntensityModelComponent.h"
#include "DirectorPolicyComponent.generated.h"

/* Everything the Director can do. These are the leaves of the decision tree. */
UENUM(BlueprintType)
enum class EDirectorAction : uint8
{
	None            UMETA(DisplayName = "Do nothing"),
	SpawnSmallGroup UMETA(DisplayName = "Spawn small group"),
	SpawnHorde      UMETA(DisplayName = "Spawn horde"),
	SpawnSpecial    UMETA(DisplayName = "Spawn special"),
	DropHealth      UMETA(DisplayName = "Drop health"),
	DropAmmo        UMETA(DisplayName = "Drop ammo")
};

/* Which Director is in charge (switchable for experiments). */
UENUM(BlueprintType)
enum class EDirectorType : uint8
{
	DecisionTree  UMETA(DisplayName = "Decision Tree"),
	FixedSchedule UMETA(DisplayName = "Fixed Schedule (baseline)"),
	Random        UMETA(DisplayName = "Random (baseline)"),
	Off           UMETA(DisplayName = "Off (no spawning)")
};

/* The inputs a decision tree question can test. */
UENUM(BlueprintType)
enum class EDTFeature : uint8
{
	IntensityError       UMETA(DisplayName = "Intensity error (T - I)"),
	Intensity            UMETA(DisplayName = "Intensity (I)"),
	TargetIntensity      UMETA(DisplayName = "Target intensity (T)"),
	PacingPhase          UMETA(DisplayName = "Pacing phase (0 Build Up, 1 Peak, 2 Fade, 3 Relax)"),
	SurvivorHealth       UMETA(DisplayName = "Survivor health (0-1)"),
	SurvivorAmmo         UMETA(DisplayName = "Survivor ammo (0-1)"),
	SurvivorMedkits      UMETA(DisplayName = "Survivor medkits"),
	EnemiesAlive         UMETA(DisplayName = "Enemies alive"),
	PickupsAlive         UMETA(DisplayName = "Pickups waiting"),
	TimeSinceLastSpawn   UMETA(DisplayName = "Seconds since last enemy spawn"),
	TimeSinceLastSpecial UMETA(DisplayName = "Seconds since last special")
};

/* A snapshot of the situation, built by the DirectorManager once per decision. */
struct FDirectorContext
{
	float TrialTime = 0.f;
	float Intensity = 0.f;
	float TargetIntensity = 0.f;
	float IntensityError = 0.f;
	EPacingPhase Phase = EPacingPhase::BuildUp;
	float SurvivorHealth = 1.f;
	float SurvivorAmmo = 1.f;
	int32 SurvivorMedkits = 0;
	int32 EnemiesAlive = 0;
	int32 PickupsAlive = 0;
	float TimeSinceLastSpawn = 1000.f;
	float TimeSinceLastSpecial = 1000.f;

	/* Value of one feature, as a number the tree can compare against a threshold. */
	float GetFeature(EDTFeature Feature) const;
};

/* One node of the decision tree. A question tests "Feature < Threshold"; a leaf holds an action. */
USTRUCT(BlueprintType)
struct FDTNode
{
	GENERATED_BODY()

	/* Human-readable description (shown in the editor and useful for the report). */
	UPROPERTY(EditAnywhere, Category = "Node")
	FString Label;

	UPROPERTY(EditAnywhere, Category = "Node")
	bool bIsLeaf = false;

	UPROPERTY(EditAnywhere, Category = "Node", meta = (EditCondition = "!bIsLeaf"))
	EDTFeature Feature = EDTFeature::IntensityError;

	UPROPERTY(EditAnywhere, Category = "Node", meta = (EditCondition = "!bIsLeaf"))
	float Threshold = 0.f;

	/* Next node if Feature < Threshold. */
	UPROPERTY(EditAnywhere, Category = "Node", meta = (EditCondition = "!bIsLeaf"))
	int32 IfLess = -1;

	/* Next node if Feature >= Threshold. */
	UPROPERTY(EditAnywhere, Category = "Node", meta = (EditCondition = "!bIsLeaf"))
	int32 IfGreaterOrEqual = -1;

	UPROPERTY(EditAnywhere, Category = "Node", meta = (EditCondition = "bIsLeaf"))
	EDirectorAction Action = EDirectorAction::None;

	static FDTNode MakeQuestion(const FString& InLabel, EDTFeature InFeature, float InThreshold, int32 InIfLess, int32 InIfGreaterOrEqual)
	{
		FDTNode Node;
		Node.Label = InLabel;
		Node.bIsLeaf = false;
		Node.Feature = InFeature;
		Node.Threshold = InThreshold;
		Node.IfLess = InIfLess;
		Node.IfGreaterOrEqual = InIfGreaterOrEqual;
		return Node;
	}

	static FDTNode MakeLeaf(const FString& InLabel, EDirectorAction InAction)
	{
		FDTNode Node;
		Node.Label = InLabel;
		Node.bIsLeaf = true;
		Node.Action = InAction;
		return Node;
	}
};

/* Base class: every Director policy implements Decide(). */
UCLASS(Abstract, ClassGroup = (Director))
class DIRECTORAI_API UDirectorPolicyComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UDirectorPolicyComponent();

	/* Choose an action for this situation. OutExplanation describes why (shown on screen / logged). */
	virtual EDirectorAction Decide(const FDirectorContext& Context, FRandomStream& Random, FString& OutExplanation);

	/* Called at the start of every trial. */
	virtual void ResetPolicy() {}

	virtual FString GetPolicyName() const { return TEXT("None"); }
};

/* The marked technique: a data-driven decision tree, editable in the Details panel. */
UCLASS(ClassGroup = (Director))
class DIRECTORAI_API UDecisionTreeDirectorComponent : public UDirectorPolicyComponent
{
	GENERATED_BODY()

public:
	UDecisionTreeDirectorComponent();

	virtual EDirectorAction Decide(const FDirectorContext& Context, FRandomStream& Random, FString& OutExplanation) override;
	virtual void ResetPolicy() override;
	virtual FString GetPolicyName() const override { return TEXT("Decision Tree"); }

	/* Builds the default tree designed for this project (see the report). */
	void BuildDefaultTree();

	const TArray<FDTNode>& GetNodes() const { return Nodes; }
	const TArray<int32>& GetNodeVisitCounts() const { return NodeVisitCounts; }

protected:
	/* The tree, stored as a list. Node RootIndex is where every decision starts. */
	UPROPERTY(EditAnywhere, Category = "Decision Tree")
	TArray<FDTNode> Nodes;

	UPROPERTY(EditAnywhere, Category = "Decision Tree", meta = (ClampMin = "0"))
	int32 RootIndex = 0;

	/* How many times each node has been visited this trial (which branches fire most). */
	UPROPERTY(VisibleInstanceOnly, Category = "Decision Tree|State")
	TArray<int32> NodeVisitCounts;
};

/* Baseline 1: a fixed, repeating schedule that ignores the player. */
UCLASS(ClassGroup = (Director))
class DIRECTORAI_API UFixedScheduleDirectorComponent : public UDirectorPolicyComponent
{
	GENERATED_BODY()

public:
	UFixedScheduleDirectorComponent();

	virtual EDirectorAction Decide(const FDirectorContext& Context, FRandomStream& Random, FString& OutExplanation) override;
	virtual void ResetPolicy() override;
	virtual FString GetPolicyName() const override { return TEXT("Fixed Schedule"); }

protected:
	/* Seconds between schedule steps. */
	UPROPERTY(EditAnywhere, Category = "Fixed Schedule", meta = (ClampMin = "0.5", Units = "s"))
	float StepInterval = 5.f;

	/* The repeating list of actions. */
	UPROPERTY(EditAnywhere, Category = "Fixed Schedule")
	TArray<EDirectorAction> Schedule;

private:
	int32 StepIndex = 0;
	float NextStepTime = 5.f;
};

/* Baseline 2: random actions. Chances are per decision (once per second by default). */
UCLASS(ClassGroup = (Director))
class DIRECTORAI_API URandomDirectorComponent : public UDirectorPolicyComponent
{
	GENERATED_BODY()

public:
	virtual EDirectorAction Decide(const FDirectorContext& Context, FRandomStream& Random, FString& OutExplanation) override;
	virtual FString GetPolicyName() const override { return TEXT("Random"); }

protected:
	// Defaults give the same expected counts per 50 s as the fixed schedule (4 small, 1 horde, 1 special, 1 health, 1 ammo).
	UPROPERTY(EditAnywhere, Category = "Random", meta = (ClampMin = "0", ClampMax = "1"))
	float SmallGroupChance = 0.08f;

	UPROPERTY(EditAnywhere, Category = "Random", meta = (ClampMin = "0", ClampMax = "1"))
	float HordeChance = 0.02f;

	UPROPERTY(EditAnywhere, Category = "Random", meta = (ClampMin = "0", ClampMax = "1"))
	float SpecialChance = 0.02f;

	UPROPERTY(EditAnywhere, Category = "Random", meta = (ClampMin = "0", ClampMax = "1"))
	float HealthDropChance = 0.02f;

	UPROPERTY(EditAnywhere, Category = "Random", meta = (ClampMin = "0", ClampMax = "1"))
	float AmmoDropChance = 0.02f;
};