#include "SurvivorCharacter.h"
#include "EnemyCharacter.h"
#include "SurvivorAIController.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/DamageType.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/DamageEvents.h"
#include "Engine/StaticMesh.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "DrawDebugHelpers.h"
#include "TimerManager.h"
#include "UObject/ConstructorHelpers.h"


namespace
{
	// Fixed key so the status line updates in place instead of stacking up.
	constexpr int32 SurvivorStatusMessageKey = 1001;
}

ASurvivorCharacter::ASurvivorCharacter()
{
	PrimaryActorTick.bCanEverTick = false;   // no per-frame logic needed

	// When no human possesses this survivor, the bot brain takes control automatically.
	AIControllerClass = ASurvivorAIController::StaticClass();
	AutoPossessAI = EAutoPossessAI::PlacedInWorldOrSpawned;

	GetCapsuleComponent()->InitCapsuleSize(42.f, 96.f);

	bUseControllerRotationYaw = false;
	UCharacterMovementComponent* Movement = GetCharacterMovement();
	Movement->bOrientRotationToMovement = true;
	Movement->RotationRate = FRotator(0.f, 720.f, 0.f);
	Movement->MaxWalkSpeed = 500.f;          // a little faster than Common enemies, so kiting is possible

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylinderMesh(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeMesh(TEXT("/Engine/BasicShapes/Cube.Cube"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> BasicMaterial(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));

	Body = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Body"));
	Body->SetupAttachment(GetCapsuleComponent());
	Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Body->SetRelativeScale3D(FVector(0.84f, 0.84f, 1.92f));
	if (CylinderMesh.Succeeded()) { Body->SetStaticMesh(CylinderMesh.Object); }

	Gun = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Gun"));
	Gun->SetupAttachment(GetCapsuleComponent());
	Gun->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Gun->SetRelativeLocation(FVector(55.f, 0.f, 20.f));
	Gun->SetRelativeScale3D(FVector(0.6f, 0.12f, 0.12f));
	if (CubeMesh.Succeeded()) { Gun->SetStaticMesh(CubeMesh.Object); }

	if (BasicMaterial.Succeeded()) { ShapeMaterial = BasicMaterial.Object; }
}

void ASurvivorCharacter::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	ApplyColours();
}

void ASurvivorCharacter::BeginPlay()
{
	Super::BeginPlay();

	SpawnTransform = GetActorTransform();   // where we respawn after death
	Health = MaxHealth;
	Ammo = FMath::Min(StartingAmmo, MaxAmmo);
	Medkits = FMath::Min(StartingMedkits, MaxMedkits);
	bIsDead = false;

	ApplyColours();
	ShowStatus();
}

void ASurvivorCharacter::ApplyColours()
{
	if (!ShapeMaterial) { return; }

	if (UMaterialInstanceDynamic* BodyMat = Body->CreateDynamicMaterialInstance(0, ShapeMaterial))
	{
		BodyMat->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.1f, 0.45f, 1.f));   // blue
	}
	if (UMaterialInstanceDynamic* GunMat = Gun->CreateDynamicMaterialInstance(0, ShapeMaterial))
	{
		GunMat->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.05f, 0.05f, 0.05f)); // near black
	}
}

bool ASurvivorCharacter::CanFire() const
{
	return !bIsDead && Ammo > 0 && (GetWorld()->GetTimeSeconds() - LastFireTime) >= FireInterval;
}

bool ASurvivorCharacter::FireWeapon(const FVector& AimDirection)
{
	if (!CanFire())
	{
		return false;
	}

	FVector Direction = AimDirection;
	Direction.Z = 0.f;                 // shoot horizontally 
	if (!Direction.Normalize())
	{
		return false;
	}

	LastFireTime = GetWorld()->GetTimeSeconds();
	--Ammo;
	++Stats.ShotsFired;
	

	// Hitscan
	const FVector Start = GetActorLocation() + Direction * (GetCapsuleComponent()->GetScaledCapsuleRadius() + 10.f);
	const FVector End = Start + Direction * WeaponRange;

	FCollisionObjectQueryParams ObjectTypes;
	ObjectTypes.AddObjectTypesToQuery(ECC_WorldStatic);   // walls and cover block shots
	ObjectTypes.AddObjectTypesToQuery(ECC_WorldDynamic);
	ObjectTypes.AddObjectTypesToQuery(ECC_Pawn);          // enemies
	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(SurvivorShot), false, this);

	FHitResult Hit;
	const bool bHitSomething = GetWorld()->LineTraceSingleByObjectType(Hit, Start, End, ObjectTypes, QueryParams);

	bool bHitEnemy = false;
	if (bHitSomething)
	{
		if (AEnemyCharacter* Enemy = Cast<AEnemyCharacter>(Hit.GetActor()))
		{
			bHitEnemy = true;
			++Stats.ShotsHit;
			UGameplayStatics::ApplyDamage(Enemy, WeaponDamage, GetController(), this, UDamageType::StaticClass());

			if (Enemy->IsDead())
			{
				++Stats.Kills;
				OnKill.Broadcast(this, Enemy);
			}
		}
	}

	if (bDrawShots)
	{
		const FVector LineEnd = bHitSomething ? Hit.ImpactPoint : End;
		DrawDebugLine(GetWorld(), Start, LineEnd, bHitEnemy ? FColor::Yellow : FColor::White, false, 0.08f, 0, 2.f);
	}

	ShowStatus();
	return true;
}

bool ASurvivorCharacter::UseMedkit()
{
	if (bIsDead || Medkits <= 0 || Health >= MaxHealth)
	{
		return false;
	}

	--Medkits;
	++Stats.MedkitsUsed;
	Health = FMath::Min(MaxHealth, Health + MedkitHealAmount);
	ShowStatus();
	return true;
}

void ASurvivorCharacter::AddAmmo(int32 Amount)
{
	Ammo = FMath::Clamp(Ammo + Amount, 0, MaxAmmo);
	ShowStatus();
}

void ASurvivorCharacter::AddMedkits(int32 Amount)
{
	Medkits = FMath::Clamp(Medkits + Amount, 0, MaxMedkits);
	ShowStatus();
}

float ASurvivorCharacter::TakeDamage(float DamageAmount, FDamageEvent const& DamageEvent, AController* EventInstigator, AActor* DamageCauser)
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
	Stats.DamageTaken += AppliedDamage;
	OnDamaged.Broadcast(this, AppliedDamage);   // the intensity model will use this (alpha term)
	ShowStatus();

	if (Health <= 0.f)
	{
		Die();
	}
	return AppliedDamage;
}

void ASurvivorCharacter::Die()
{
	bIsDead = true;
	++Stats.Deaths;

	GetCharacterMovement()->StopMovementImmediately();
	GetCharacterMovement()->DisableMovement();
	SetActorEnableCollision(false);
	SetActorHiddenInGame(true);

	OnDied.Broadcast(this);

	if (bShowStatusOnScreen && GEngine)
	{
		GEngine->AddOnScreenDebugMessage(-1, 3.f, FColor::Orange, TEXT("Survivor died"));
	}

	if (bAutoRespawn)
	{
		GetWorldTimerManager().SetTimer(RespawnTimer, this, &ASurvivorCharacter::Respawn, RespawnDelay, false);
	}
}

void ASurvivorCharacter::Respawn()
{
	SetActorTransform(SpawnTransform, false, nullptr, ETeleportType::TeleportPhysics);

	Health = MaxHealth;
	Ammo = FMath::Min(StartingAmmo, MaxAmmo);
	Medkits = FMath::Min(StartingMedkits, MaxMedkits);
	bIsDead = false;

	SetActorHiddenInGame(false);
	SetActorEnableCollision(true);
	GetCharacterMovement()->SetMovementMode(MOVE_Walking);

	ShowStatus();
}

void ASurvivorCharacter::ShowStatus() const
{
	if (!bShowStatusOnScreen || !GEngine)
	{
		return;
	}

	GEngine->AddOnScreenDebugMessage(SurvivorStatusMessageKey, 30.f, FColor::Cyan,
		FString::Printf(TEXT("Survivor  HP %.0f/%.0f   Ammo %d/%d   Medkits %d   Kills %d   Deaths %d"),
			Health, MaxHealth, Ammo, MaxAmmo, Medkits, Stats.Kills, Stats.Deaths));
}