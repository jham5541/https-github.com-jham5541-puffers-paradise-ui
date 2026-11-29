#include "Destruction/PuffersDestructibleComponent.h"
#include "Destruction/PuffersDestructionSubsystem.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Controller.h"
#include "GameFramework/Pawn.h"
#include "GeometryCollection/GeometryCollectionComponent.h"
#include "Kismet/GameplayStatics.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Sound/SoundBase.h"

UPuffersDestructibleComponent::UPuffersDestructibleComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

void UPuffersDestructibleComponent::BeginPlay()
{
	Super::BeginPlay();
	AActor* Owner = GetOwner();
	Collection = Owner ? Owner->FindComponentByClass<UGeometryCollectionComponent>() : nullptr;
	const UPuffersDestructionSubsystem* D = GetWorld()->GetSubsystem<UPuffersDestructionSubsystem>();
	if (const FPuffersDestructionProfile* P = D ? D->FindProfile(ProfileId) : nullptr)
	{
		Profile = *P;
	}
	else
	{
		Profile.Id = ProfileId;
		UE_LOG(LogTemp, Warning, TEXT("%s: destruction profile %s not found, using defaults"), *GetNameSafe(Owner), *ProfileId.ToString());
	}
	Health = Profile.Health;
	if (!Owner || !Owner->HasAuthority())
	{
		return;  // clients only see the replicated result
	}
	Owner->OnTakePointDamage.AddDynamic(this, &UPuffersDestructibleComponent::HandlePointDamage);
	Owner->OnTakeRadialDamage.AddDynamic(this, &UPuffersDestructibleComponent::HandleRadialDamage);
	Owner->OnTakeAnyDamage.AddDynamic(this, &UPuffersDestructibleComponent::HandleAnyDamage);
	if (Collection && bDamageFromImpacts)
	{
		Collection->SetNotifyRigidBodyCollision(true);
		Collection->OnComponentHit.AddDynamic(this, &UPuffersDestructibleComponent::HandleHit);
	}
}

void UPuffersDestructibleComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	if (UPuffersDestructionSubsystem* D = GetWorld() ? GetWorld()->GetSubsystem<UPuffersDestructionSubsystem>() : nullptr)
	{
		D->NotifyRemoved(this);
	}
	Super::EndPlay(Reason);
}

float UPuffersDestructibleComponent::ApplyDestructionDamage(float Damage, FVector Location, AController* Instigator)
{
	AActor* Owner = GetOwner();
	UPuffersDestructionSubsystem* D = GetWorld()->GetSubsystem<UPuffersDestructionSubsystem>();
	if (!Owner || !Owner->HasAuthority() || !D || bBroken)
	{
		return 0.f;
	}
	const float Strain = PuffersDestruction::StrainForDamage(Profile, Damage);
	if (Strain <= 0.f)
	{
		return 0.f;
	}
	D->ApplyStrain(Location, Profile.StrainRadiusCm, Strain, Damage * Profile.PushPerDamage);
	Health -= Damage;
	OnDamaged.Broadcast(this, Damage, Location);
	if (Health <= 0.f)
	{
		Collapse(Instigator);
	}
	return Strain;
}

void UPuffersDestructibleComponent::Collapse(AController* Instigator)
{
	if (bBroken)
	{
		return;
	}
	bBroken = true;
	Health = 0.f;
	if (Collection)
	{
		Collection->CrumbleActiveClusters();
	}
	const FVector At = GetOwner()->GetActorLocation();
	if (USoundBase* Sound = Cast<USoundBase>(Profile.BreakSound.TryLoad()))
	{
		UGameplayStatics::PlaySoundAtLocation(this, Sound, At);
	}
	if (UNiagaraSystem* FX = Cast<UNiagaraSystem>(Profile.BreakFX.TryLoad()))
	{
		UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, FX, At);
	}
	if (UPuffersDestructionSubsystem* D = GetWorld()->GetSubsystem<UPuffersDestructionSubsystem>())
	{
		D->NotifyBroken(this);
	}
	OnBroken.Broadcast(this, Instigator);
}

void UPuffersDestructibleComponent::HandlePointDamage(AActor*, float Damage, AController* InstigatedBy, FVector HitLocation, UPrimitiveComponent*, FName, FVector, const UDamageType*, AActor*)
{
	LastTypedDamageTime = GetWorld()->GetTimeSeconds();
	ApplyDestructionDamage(Damage, HitLocation, InstigatedBy);
}

void UPuffersDestructibleComponent::HandleRadialDamage(AActor*, float Damage, const UDamageType*, FVector Origin, const FHitResult& HitInfo, AController* InstigatedBy, AActor*)
{
	LastTypedDamageTime = GetWorld()->GetTimeSeconds();
	ApplyDestructionDamage(Damage, HitInfo.bBlockingHit ? FVector(HitInfo.ImpactPoint) : Origin, InstigatedBy);
}

void UPuffersDestructibleComponent::HandleAnyDamage(AActor* DamagedActor, float Damage, const UDamageType*, AController* InstigatedBy, AActor*)
{
	// Point and radial damage also fire this right after their own event; only plain ApplyDamage gets here alone.
	if (LastTypedDamageTime == GetWorld()->GetTimeSeconds())
	{
		return;
	}
	ApplyDestructionDamage(Damage, DamagedActor->GetActorLocation(), InstigatedBy);
}

void UPuffersDestructibleComponent::HandleHit(UPrimitiveComponent*, AActor* OtherActor, UPrimitiveComponent*, FVector NormalImpulse, const FHitResult& Hit)
{
	const double Now = GetWorld()->GetTimeSeconds();
	if (!OtherActor || OtherActor == GetOwner() || Now - LastImpactTime < 0.1)
	{
		return;
	}
	const UPuffersDestructionSubsystem* D = GetWorld()->GetSubsystem<UPuffersDestructionSubsystem>();
	const float Damage = D ? PuffersDestruction::DamageFromImpulse(D->GetConfig(), NormalImpulse.Size()) : 0.f;
	if (Damage > 0.f)
	{
		LastImpactTime = Now;
		APawn* Pawn = Cast<APawn>(OtherActor);
		ApplyDestructionDamage(Damage, Hit.ImpactPoint, Pawn ? Pawn->GetController() : nullptr);
	}
}
