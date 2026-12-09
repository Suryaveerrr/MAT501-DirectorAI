#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "../Director/DirectorPolicyComponent.h"
#include "../Director/IntensityModelComponent.h"
#include "DirectorHUD.generated.h"

class ADirectorManager;

UCLASS()
class DIRECTORAI_API ADirectorHUD : public AHUD
{
	GENERATED_BODY()

public:
	ADirectorHUD();

	virtual void DrawHUD() override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** Width of the HUD column on the left, as a fraction of the screen width. */
	UPROPERTY(EditAnywhere, Category = "HUD", meta = (ClampMin = "0.2", ClampMax = "0.6"))
	float PanelWidthFraction = 0.38f;

	/** How many seconds of history the graph shows. */
	UPROPERTY(EditAnywhere, Category = "HUD", meta = (ClampMin = "10", Units = "s"))
	float GraphWindowSeconds = 120.f;

	/** How often a point is added to the graph (game time). */
	UPROPERTY(EditAnywhere, Category = "HUD", meta = (ClampMin = "0.05", Units = "s"))
	float SampleInterval = 0.25f;

	/** |error| at or below this counts as "on target" for the running score. */
	UPROPERTY(EditAnywhere, Category = "HUD", meta = (ClampMin = "0"))
	float InBandTolerance = 10.f;

	/** Hide the old on-screen debug text while the HUD is showing (restored when play ends). */
	UPROPERTY(EditAnywhere, Category = "HUD")
	bool bHideEngineDebugMessages = true;

	/** Text size multiplier. */
	UPROPERTY(EditAnywhere, Category = "HUD", meta = (ClampMin = "0.5", ClampMax = "3"))
	float TextScale = 1.f;

	UPROPERTY(EditAnywhere, Category = "HUD")
	bool bShowPanel = true;

	UPROPERTY(EditAnywhere, Category = "HUD")
	bool bShowGraph = true;

private:
	struct FSample
	{
		float Time;
		float Intensity;
		float Target;
		EPacingPhase Phase;
	};

	struct FActionMarker
	{
		float Time;
		EDirectorAction Action;
	};

	ADirectorManager* FindManager();
	void HandleToggleKeys();
	void RecordSamples(ADirectorManager* Manager);
	void ResetHistory();

	/** Draws the info panel at (Left, Top) and returns the Y coordinate of its bottom edge. */
	float DrawInfoPanel(ADirectorManager* Manager, float Left, float Top, float Width);
	void DrawGraph(ADirectorManager* Manager, float Left, float Top, float Width, float Bottom);

	float LineHeight() const { return 16.f * TextScale; }

	static FLinearColor PhaseColour(EPacingPhase Phase);
	static FLinearColor ActionColour(EDirectorAction Action);
	static FString ActionShortLabel(EDirectorAction Action);

	TWeakObjectPtr<ADirectorManager> CachedManager;
	TArray<FSample> Samples;
	TArray<FActionMarker> Markers;

	float LastSampleWorldTime = -1000.f;
	float LastTrialTime = 0.f;
	int32 LastSeenDecisionCount = 0;

	// Running tracking scores since the start of the trial
	double SumAbsError = 0.0;
	int32 ErrorSampleCount = 0;
	int32 InBandCount = 0;

	bool bPreviousDebugMessages = true;
};