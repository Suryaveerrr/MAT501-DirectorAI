#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Pickup.generated.h"

class USphereComponent;
class UStaticMeshComponent;
class URotatingMovementComponent;
class UMaterialInterface;
class ASurvivorCharacter;

UENUM(BlueprintType)
enum class EPickupType : uint8
{
	Health UMETA(DisplayName = "Health (medkit)"),
	Ammo   UMETA(DisplayName = "Ammo")
};

UCLASS()
class DIRECTORAI_API APickup : public AActor
{
	GENERATED_BODY()

public:
	APickup();

	virtual void OnConstruction(const FTransform& Transform) override;

	/* Changes the pickup type (used by the Director when spawning). */
	void SetPickupType(EPickupType NewType);
	EPickupType GetPickupType() const { return PickupType; }

	/* True if the survivor has room for this pickup right now. */
	bool IsUsefulTo(const ASurvivorCharacter* Survivor) const;

protected:
	virtual void BeginPlay() override;

	UPROPERTY(EditAnywhere, Category = "Pickup")
	EPickupType PickupType = EPickupType::Health;

	/* Medkits given by a health pickup. */
	UPROPERTY(EditAnywhere, Category = "Pickup", meta = (ClampMin = "1"))
	int32 MedkitAmount = 1;

	/* Rounds of ammo given by an ammo pickup. */
	UPROPERTY(EditAnywhere, Category = "Pickup", meta = (ClampMin = "1"))
	int32 AmmoAmount = 60;

	/* Seconds before an uncollected pickup disappears. 0 = never. */
	UPROPERTY(EditAnywhere, Category = "Pickup", meta = (ClampMin = "0", Units = "s"))
	float Lifetime = 45.f;

	/* Invisible sphere: walking into it collects the pickup. */
	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<USphereComponent> Trigger;

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UStaticMeshComponent> Mesh;

	/* Slowly spins the pickup so it stands out. */
	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<URotatingMovementComponent> Spinner;

private:
	UFUNCTION()
	void OnTriggerOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp,
		int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult);

	/* Gives the pickup to the survivor if it is useful, then removes the pickup. */
	void TryGiveTo(ASurvivorCharacter* Survivor);

	/* Green for health, orange for ammo. */
	void ApplyVisuals();

	UPROPERTY()
	TObjectPtr<UMaterialInterface> ShapeMaterial;
};