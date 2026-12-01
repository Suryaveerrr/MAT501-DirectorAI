#include "EnemyCharacter.h"
#include "EnemyAIController.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/DamageEvents.h"
#include "Engine/StaticMesh.h"
#include "UObject/ConstructorHelpers.h"

AEnemyCharacter::AEnemyCharacter()
{
	// No per-frame logic: the AI controller thinks on a timer instead (cheaper).
	PrimaryActorTick.bCanEverTick = false;

	// Use our enemy brain, and give every enemy one automatically when placed or spawned.
	AIControllerClass = AEnemyAIController::StaticClass();
	AutoPossessAI = EAutoPossessAI::PlacedInWorldOrSpawned;

	// Collision capsule: 80 cm wide, 180 cm tall.
	GetCapsuleComponent()->InitCapsuleSize(40.f, 90.f);

	// Face the direction of movement; use avoidance so a horde doesn't pile into one spot.
	bUseControllerRotationYaw = false;
	UCharacterMovementComponent* Movement = GetCharacterMovement();
	Movement->bOrientRotationToMovement = true;
	Movement->RotationRate = FRotator(0.f, 540.f, 0.f);
	Movement->bUseRVOAvoidance = true;
	Movement->AvoidanceConsiderationRadius = 200.f;

	// Visible body: Unreal's basic cylinder scaled to fit the capsule. Collision is handled by the capsule.
	Body = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Body"));
	Body->SetupAttachment(GetCapsuleComponent());
	Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Body->SetRelativeScale3D(FVector(0.8f, 0.8f, 1.8f));

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylinderMesh(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	if (CylinderMesh.Succeeded())
	{
		Body->SetStaticMesh(CylinderMesh.Object);
	}

	static ConstructorHelpers::FObjectFinder<UMaterialInterface> ShapeMaterial(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	if (ShapeMaterial.Succeeded())
	{
		BodyMaterial = ShapeMaterial.Object;
	}

	// Default stats. Common keeps the struct defaults; Special is slower, tougher and hits harder.
	CommonStats.Colour = FLinearColor(0.9f, 0.15f, 0.1f);   // red

	SpecialStats.MaxHealth = 300.f;
	SpecialStats.MoveSpeed = 300.f;
	SpecialStats.AttackDamage = 25.f;
	SpecialStats.AttackRange = 180.f;
	SpecialStats.AttackCooldown = 2.f;
	SpecialStats.BodyScale = 1.4f;
	SpecialStats.Colour = FLinearColor(0.5f, 0.f, 0.8f);  // purple
}

void AEnemyCharacter::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	ApplyTypeSettings();
}

void AEnemyCharacter::BeginPlay()
{
	Super::BeginPlay();
	ApplyTypeSettings();
	Health = GetStats().MaxHealth;
	bIsDead = false;
}

void AEnemyCharacter::SetEnemyType(EEnemyType NewType)
{
	EnemyType = NewType;
	ApplyTypeSettings();
	Health = GetStats().MaxHealth;
}

void AEnemyCharacter::ApplyTypeSettings()
{
	const FEnemyStats& Stats = GetStats();

	GetCharacterMovement()->MaxWalkSpeed = Stats.MoveSpeed;
	SetActorScale3D(FVector(Stats.BodyScale));

	// Colour the body using the basic shape material's "Color" parameter.
	if (Body && BodyMaterial)
	{
		if (UMaterialInstanceDynamic* Material = Body->CreateDynamicMaterialInstance(0, BodyMaterial))
		{
			Material->SetVectorParameterValue(TEXT("Color"), Stats.Colour);
		}
	}
}

float AEnemyCharacter::TakeDamage(float DamageAmount, FDamageEvent const& DamageEvent, AController* EventInstigator, AActor* DamageCauser)
{
	if (bIsDead)
	{
		return 0.f;
	}

	const float AppliedDamage = Super::TakeDamage(DamageAmount, DamageEvent, EventInstigator, DamageCauser);
	if (AppliedDamage <= 0.f)
	{
		return 0.f;
	}

	Health = FMath::Max(0.f, Health - AppliedDamage);
	if (Health <= 0.f)
	{
		Die();
	}
	return AppliedDamage;
}

void AEnemyCharacter::Die()
{
	bIsDead = true;
	OnEnemyDied.Broadcast(this);   // let listeners (e.g. the Director) know
	Destroy();                     // removes the enemy; its AI controller is cleaned up by Unreal
}