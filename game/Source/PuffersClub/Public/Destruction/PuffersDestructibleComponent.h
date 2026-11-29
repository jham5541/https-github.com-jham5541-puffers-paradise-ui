// Put this on any actor with a Geometry Collection (Blender imports tagged puffers_destruct get it
// automatically through BP_PuffersDestructible). It turns normal Unreal damage into Chaos breaking:
//   - ApplyPointDamage / ApplyRadialDamage / ApplyDamage from weapons and explosions,
//   - vehicle and physics impacts (impulse converted to damage),
// using the profile from Content/Data/Destruction/Destruction.json. When Health runs out the whole
// object crumbles, debris is cleaned up on the render tier's schedule, and world props rebuild later.
// Damage only counts on the server; the Geometry Collection component should have replication enabled.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Destruction/PuffersDestructionTypes.h"
#include "PuffersDestructibleComponent.generated.h"

class UGeometryCollectionComponent;
class UPrimitiveComponent;
class UDamageType;
class AController;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FPuffersDestructibleDamaged, UPuffersDestructibleComponent*, Component, float, Damage, FVector, Location);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FPuffersDestructibleBroken, UPuffersDestructibleComponent*, Component, AController*, BrokenBy);

UCLASS(ClassGroup = (Puffers), meta = (BlueprintSpawnableComponent))
class PUFFERSCLUB_API UPuffersDestructibleComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UPuffersDestructibleComponent();

	// Destruction.json profile id: Glass, Wood, Plaster, Brick, Concrete, Metal, Plastic, Prop.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Destruction")
	FName ProfileId = TEXT("Prop");

	// Rebuild after the profile's RepairSeconds (turn off for things a mission must keep broken).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Destruction")
	bool bAutoRepair = true;

	// Player builds and story set pieces can opt out of vehicle-impact damage.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Destruction")
	bool bDamageFromImpacts = true;

	UPROPERTY(BlueprintReadOnly, Category = "Destruction")
	float Health = 0.f;

	UPROPERTY(BlueprintReadOnly, Category = "Destruction")
	bool bBroken = false;

	UPROPERTY(BlueprintAssignable, Category = "Destruction")
	FPuffersDestructibleDamaged OnDamaged;

	UPROPERTY(BlueprintAssignable, Category = "Destruction")
	FPuffersDestructibleBroken OnBroken;

	// Main entry point. Returns the strain applied (0 if the hit was too weak or this isn't the server).
	UFUNCTION(BlueprintCallable, Category = "Destruction")
	float ApplyDestructionDamage(float Damage, FVector Location, AController* Instigator);

	UFUNCTION(BlueprintPure, Category = "Destruction")
	UGeometryCollectionComponent* GetGeometryCollection() const { return Collection; }

	const FPuffersDestructionProfile& GetProfile() const { return Profile; }

	// Crumble everything that's left (used when Health hits 0 and by the budget clean-up).
	void Collapse(AController* Instigator);

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

private:
	UFUNCTION()
	void HandlePointDamage(AActor* DamagedActor, float Damage, AController* InstigatedBy, FVector HitLocation, UPrimitiveComponent* HitComponent, FName BoneName, FVector ShotFromDirection, const UDamageType* DamageType, AActor* DamageCauser);

	UFUNCTION()
	void HandleRadialDamage(AActor* DamagedActor, float Damage, const UDamageType* DamageType, FVector Origin, const FHitResult& HitInfo, AController* InstigatedBy, AActor* DamageCauser);

	UFUNCTION()
	void HandleAnyDamage(AActor* DamagedActor, float Damage, const UDamageType* DamageType, AController* InstigatedBy, AActor* DamageCauser);

	UFUNCTION()
	void HandleHit(UPrimitiveComponent* HitComp, AActor* OtherActor, UPrimitiveComponent* OtherComp, FVector NormalImpulse, const FHitResult& Hit);

	UPROPERTY(Transient)
	TObjectPtr<UGeometryCollectionComponent> Collection;

	FPuffersDestructionProfile Profile;
	double LastTypedDamageTime = -1.0;
	double LastImpactTime = -1.0;
};
