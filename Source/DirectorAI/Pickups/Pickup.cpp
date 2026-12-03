#include "Pickup.h"
#include "SurvivorCharacter.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "GameFramework/RotatingMovementComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/StaticMesh.h"
#include "UObject/ConstructorHelpers.h"

APickup::APickup()
{
	PrimaryActorTick.bCanEverTick = false;

	// Trigger sphere is the root: it detects survivors walking into it.
	Trigger = CreateDefaultSubobject<USphereComponent>(TEXT("Trigger"));
	Trigger->InitSphereRadius(100.f);
	Trigger->SetCollisionProfileName(TEXT("OverlapAllDynamic"));
	Trigger->SetGenerateOverlapEvents(true);
	RootComponent = Trigger;

	// Visible box (no collision, so characters walk over it).
	Mesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Mesh"));
	Mesh->SetupAttachment(Trigger);
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Mesh->SetRelativeScale3D(FVector(0.5f));

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeMesh(TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (CubeMesh.Succeeded())
	{
		Mesh->SetStaticMesh(CubeMesh.Object);
	}

	static ConstructorHelpers::FObjectFinder<UMaterialInterface> BasicMaterial(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	if (BasicMaterial.Succeeded())
	{
		ShapeMaterial = BasicMaterial.Object;
	}

	Spinner = CreateDefaultSubobject<URotatingMovementComponent>(TEXT("Spinner"));
	Spinner->RotationRate = FRotator(0.f, 90.f, 0.f);
}

void APickup::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	ApplyVisuals();
}

void APickup::BeginPlay()
{
	Super::BeginPlay();
	ApplyVisuals();

	Trigger->OnComponentBeginOverlap.AddDynamic(this, &APickup::OnTriggerOverlap);

	if (Lifetime > 0.f)
	{
		SetLifeSpan(Lifetime);   // Unreal destroys the actor automatically after this many seconds
	}

	// If we spawned on top of a survivor, give it straight away.
	TArray<AActor*> OverlappingSurvivors;
	GetOverlappingActors(OverlappingSurvivors, ASurvivorCharacter::StaticClass());
	for (AActor* Actor : OverlappingSurvivors)
	{
		TryGiveTo(Cast<ASurvivorCharacter>(Actor));
		if (IsActorBeingDestroyed())
		{
			return;
		}
	}
}

void APickup::SetPickupType(EPickupType NewType)
{
	PickupType = NewType;
	ApplyVisuals();
}

bool APickup::IsUsefulTo(const ASurvivorCharacter* Survivor) const
{
	if (!Survivor || Survivor->IsDead())
	{
		return false;
	}

	return PickupType == EPickupType::Health
		? Survivor->GetMedkits() < Survivor->GetMaxMedkits()
		: Survivor->GetAmmo() < Survivor->GetMaxAmmo();
}

void APickup::OnTriggerOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp,
	int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult)
{
	TryGiveTo(Cast<ASurvivorCharacter>(OtherActor));   // enemies are ignored (the cast fails)
}

void APickup::TryGiveTo(ASurvivorCharacter* Survivor)
{
	if (!IsUsefulTo(Survivor))
	{
		return;   // not a survivor, or it is already full: leave the pickup where it is
	}

	if (PickupType == EPickupType::Health)
	{
		Survivor->AddMedkits(MedkitAmount);
	}
	else
	{
		Survivor->AddAmmo(AmmoAmount);
	}

	Survivor->OnPickupCollected();
	Destroy();
}

void APickup::ApplyVisuals()
{
	if (!Mesh || !ShapeMaterial)
	{
		return;
	}

	if (UMaterialInstanceDynamic* Material = Mesh->CreateDynamicMaterialInstance(0, ShapeMaterial))
	{
		const FLinearColor Colour = (PickupType == EPickupType::Health)
			? FLinearColor(0.1f, 0.85f, 0.2f)    // green = medkit
			: FLinearColor(1.f, 0.65f, 0.f);     // orange = ammo
		Material->SetVectorParameterValue(TEXT("Color"), Colour);
	}
}