#include "SurvivorCharacter.h"
#include "EnemyCharacter.h"
#include "SurvivorAIController.h"
#include "EngineUtils.h"
#include "NavigationSystem.h"
#include "AI/NavigationSystemBase.h"
#include "NavigationPath.h"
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
		
		const FVector Muzzle = Gun ? Gun->GetComponentLocation() + Direction * 30.f : Start;
		const FVector LineEnd = bHitSomething ? Hit.ImpactPoint : End;
		const FColor ShotColour = bHitEnemy ? FColor::Yellow : FColor::White;

		DrawDebugLine(GetWorld(), Muzzle, LineEnd, ShotColour, false, 0.12f, SDPG_Foreground, 6.f);
		if (bHitSomething)
		{
			DrawDebugPoint(GetWorld(), LineEnd, 14.f, ShotColour, false, 0.12f, SDPG_Foreground);   // impact marker
		}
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
	SetActorLocationAndRotation(FindSafeRespawnLocation(), SpawnTransform.GetRotation(), false, nullptr, ETeleportType::TeleportPhysics);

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
		FString::Printf(TEXT("Survivor  HP %.0f/%.0f   Ammo %d/%d   Medkits %d/%d   Kills %d   Deaths %d   Pickups %d"),
			Health, MaxHealth, Ammo, MaxAmmo, Medkits, MaxMedkits, Stats.Kills, Stats.Deaths, Stats.PickupsCollected));
}

FVector ASurvivorCharacter::FindSafeRespawnLocation() const
{
	const FVector Start = SpawnTransform.GetLocation();

	UNavigationSystemV1* NavSystem = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld());
	if (!NavSystem || RespawnSearchRadius <= 0.f)
	{
		return Start;
	}

	TArray<FVector> EnemyLocations;
	for (TActorIterator<AEnemyCharacter> It(GetWorld()); It; ++It)
	{
		if (*It && !It->IsDead())
		{
			EnemyLocations.Add(It->GetActorLocation());
		}
	}
	if (EnemyLocations.Num() == 0)
	{
		return Start;
	}

	// Candidates: the start point (Index 0) plus 8 points on a ring around it.
	FVector Best = Start;
	float BestClearance = -1.f;
	bool bFoundNavPoint = false;

	for (int32 Index = 0; Index <= 8; ++Index)
	{
		FVector Candidate = Start;
		if (Index > 0)
		{
			Candidate += FVector::ForwardVector.RotateAngleAxis(45.f * (Index - 1), FVector::UpVector) * RespawnSearchRadius;
		}

		FNavLocation PointOnNavmesh;
		if (!NavSystem->ProjectPointToNavigation(Candidate, PointOnNavmesh, FVector(100.f, 100.f, 300.f)))
		{
			continue;
		}

		// Must be reachable on foot from the start point (rules out unreachable spots such as the top of a cover block).
		if (Index > 0)
		{
			const UNavigationPath* Path = UNavigationSystemV1::FindPathToLocationSynchronously(GetWorld(), Start, PointOnNavmesh.Location);
			if (!Path || !Path->IsValid() || Path->IsPartial())
			{
				continue;
			}
		}

		float Clearance = TNumericLimits<float>::Max();
		for (const FVector& Enemy : EnemyLocations)
		{
			Clearance = FMath::Min(Clearance, FVector::Dist2D(PointOnNavmesh.Location, Enemy));
		}

		if (Clearance > BestClearance)
		{
			BestClearance = Clearance;
			Best = PointOnNavmesh.Location;
			bFoundNavPoint = true;
		}
	}

	// The navmesh point is on the floor: lift the capsule so the survivor stands on it.
	if (bFoundNavPoint)
	{
		Best.Z += GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 5.f;
	}
	return Best;
}

void ASurvivorCharacter::ResetForTrial()
{
	GetWorldTimerManager().ClearTimer(RespawnTimer);

	SetActorLocationAndRotation(SpawnTransform.GetLocation(), SpawnTransform.GetRotation(), false, nullptr, ETeleportType::TeleportPhysics);

	Health = MaxHealth;
	Ammo = FMath::Min(StartingAmmo, MaxAmmo);
	Medkits = FMath::Min(StartingMedkits, MaxMedkits);
	bIsDead = false;
	LastFireTime = -1000.f;

	SetActorHiddenInGame(false);
	SetActorEnableCollision(true);
	GetCharacterMovement()->StopMovementImmediately();
	GetCharacterMovement()->SetMovementMode(MOVE_Walking);

	ResetStats();
	ShowStatus();
}