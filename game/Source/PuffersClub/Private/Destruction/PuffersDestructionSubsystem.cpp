#include "Destruction/PuffersDestructionSubsystem.h"
#include "Destruction/PuffersDestructibleComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Field/FieldSystemActor.h"
#include "Field/FieldSystemComponent.h"
#include "GameFramework/PlayerController.h"
#include "GeometryCollection/GeometryCollectionComponent.h"
#include "HAL/IConsoleManager.h"
#include "JsonObjectConverter.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Rendering/PuffersRenderTierSubsystem.h"
#include "UObject/UObjectGlobals.h"

DEFINE_LOG_CATEGORY_STATIC(LogPuffersDestruction, Log, All);

void UPuffersDestructionSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	ReloadConfig();
}

bool UPuffersDestructionSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

TStatId UPuffersDestructionSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UPuffersDestructionSubsystem, STATGROUP_Tickables);
}

bool UPuffersDestructionSubsystem::ReloadConfig()
{
	FString Json;
	const FString Path = FPaths::ProjectContentDir() / TEXT("Data/Destruction/Destruction.json");
	if (!FFileHelper::LoadFileToString(Json, *Path) || !FJsonObjectConverter::JsonObjectStringToUStruct(Json, &Config, 0, 0))
	{
		UE_LOG(LogPuffersDestruction, Error, TEXT("Couldn't read %s"), *Path);
		return false;
	}
	UE_LOG(LogPuffersDestruction, Log, TEXT("Loaded %d destruction profiles"), Config.Profiles.Num());
	return true;
}

FPuffersDestructionTier UPuffersDestructionSubsystem::GetTier() const
{
	FName Tier = TEXT("Medium");
	if (const UPuffersRenderTierSubsystem* Render = UPuffersRenderTierSubsystem::Get())
	{
		static const FName Names[] = { TEXT("Low"), TEXT("Medium"), TEXT("High"), TEXT("Ultra") };
		Tier = Names[FMath::Clamp((int32)Render->GetTier(), 0, 3)];
	}
	return PuffersDestruction::TierFor(Config, Tier);
}

AFieldSystemActor* UPuffersDestructionSubsystem::GetFieldActor()
{
	if (!FieldActor)
	{
		FActorSpawnParameters Params;
		Params.ObjectFlags |= RF_Transient;
		FieldActor = GetWorld()->SpawnActor<AFieldSystemActor>(Params);
	}
	return FieldActor;
}

void UPuffersDestructionSubsystem::ApplyStrain(const FVector& Location, float RadiusCm, float Strain, float PushSpeed)
{
	AFieldSystemActor* Field = GetFieldActor();
	UFieldSystemComponent* FieldComp = Field ? Field->GetFieldSystemComponent() : nullptr;
	if (!FieldComp || Strain <= 0.f)
	{
		return;
	}
	FieldComp->ApplyStrainField(true, Location, RadiusCm, Strain, 1);
	if (PushSpeed > 0.f)
	{
		FieldComp->ApplyRadialVelocity(true, Location, PushSpeed);
	}
}

void UPuffersDestructionSubsystem::NotifyBroken(UPuffersDestructibleComponent* Component)
{
	if (!Component)
	{
		return;
	}
	const double Now = GetWorld()->GetTimeSeconds();
	const FPuffersDestructionProfile& P = Component->GetProfile();
	FBrokenEntry& E = Broken.AddDefaulted_GetRef();
	E.Component = Component;
	E.BrokenAt = Now;
	E.CleanupAt = Now + P.DebrisSeconds * GetTier().DebrisLifetimeScale;
	E.RepairAt = Component->bAutoRepair && P.RepairSeconds > 0.f ? Now + FMath::Max(P.RepairSeconds, P.DebrisSeconds) : 0.0;
	EnforceBudget();
}

void UPuffersDestructionSubsystem::NotifyRemoved(UPuffersDestructibleComponent* Component)
{
	Broken.RemoveAll([Component](const FBrokenEntry& E) { return !E.Component.IsValid() || E.Component.Get() == Component; });
}

void UPuffersDestructionSubsystem::EnforceBudget()
{
	const int32 Max = FMath::Max(1, GetTier().MaxBrokenActors);
	// Oldest first: pull their debris forward so it's cleaned up on the next check.
	const double Now = GetWorld()->GetTimeSeconds();
	for (int32 i = 0; i < Broken.Num() - Max; ++i)
	{
		Broken[i].CleanupAt = FMath::Min(Broken[i].CleanupAt, Now);
	}
}

bool UPuffersDestructionSubsystem::IsSeenByAnyPlayer(const AActor* Actor) const
{
	if (!Actor)
	{
		return false;
	}
	if (Actor->WasRecentlyRendered(1.0f))
	{
		return true;
	}
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		const APlayerController* PC = It->Get();
		if (PC && PC->PlayerCameraManager && FVector::DistSquared(PC->PlayerCameraManager->GetCameraLocation(), Actor->GetActorLocation()) < FMath::Square(5000.f))
		{
			return true;
		}
	}
	return false;
}

void UPuffersDestructionSubsystem::Repair(AActor* Old)
{
	// Spawn a fresh copy from the broken actor (same class, same properties), then remove the wreck.
	FActorSpawnParameters Params;
	Params.Template = Old;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	const FTransform Where = Old->GetActorTransform();
	if (AActor* Fresh = GetWorld()->SpawnActor(Old->GetClass(), &Where, Params))
	{
		Fresh->SetActorHiddenInGame(false);
		Fresh->SetActorEnableCollision(true);
	}
	Old->Destroy();
}

void UPuffersDestructionSubsystem::Tick(float DeltaTime)
{
	CheckAccumulator += DeltaTime;
	if (CheckAccumulator < 1.f || Broken.Num() == 0)
	{
		return;
	}
	CheckAccumulator = 0.f;
	const double Now = GetWorld()->GetTimeSeconds();
	TArray<AActor*> ToRepair;
	for (int32 i = Broken.Num() - 1; i >= 0; --i)
	{
		FBrokenEntry& E = Broken[i];
		UPuffersDestructibleComponent* C = E.Component.Get();
		AActor* Owner = C ? C->GetOwner() : nullptr;
		if (!Owner)
		{
			Broken.RemoveAtSwap(i);
			continue;
		}
		if (E.CleanupAt > 0.0 && Now >= E.CleanupAt && !IsSeenByAnyPlayer(Owner))
		{
			// Debris goes away out of sight; collision off so nobody trips on invisible rubble.
			Owner->SetActorHiddenInGame(true);
			Owner->SetActorEnableCollision(false);
			E.CleanupAt = 0.0;
			if (E.RepairAt == 0.0)
			{
				Owner->Destroy();
				Broken.RemoveAtSwap(i);
				continue;
			}
		}
		if (E.RepairAt > 0.0 && Now >= E.RepairAt && !IsSeenByAnyPlayer(Owner))
		{
			ToRepair.Add(Owner);
			Broken.RemoveAtSwap(i);
		}
	}
	for (AActor* A : ToRepair)
	{
		Repair(A);
	}
}

FString UPuffersDestructionSubsystem::Describe() const
{
	const FPuffersDestructionTier T = GetTier();
	FString Out = FString::Printf(TEXT("Destruction: tier %s (max %d broken, debris x%.2f, fracture level %d), %d broken now\n"),
		*T.Tier.ToString(), T.MaxBrokenActors, T.DebrisLifetimeScale, T.MaxFractureLevel, Broken.Num());
	for (const FPuffersDestructionProfile& P : Config.Profiles)
	{
		Out += FString::Printf(TEXT("  %-9s health %5.0f  min %3.0f  strain/dmg %7.0f  radius %4.0f cm  repair %4.0f s\n"),
			*P.Id.ToString(), P.Health, P.MinDamage, P.StrainPerDamage, P.StrainRadiusCm, P.RepairSeconds);
	}
	return Out;
}

static FAutoConsoleCommandWithWorld GPuffersDestructionInfo(
	TEXT("puffers.Destruction.Info"),
	TEXT("Show destruction profiles, the render-tier budget and how many objects are broken."),
	FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
	{
		if (const UPuffersDestructionSubsystem* D = World ? World->GetSubsystem<UPuffersDestructionSubsystem>() : nullptr)
		{
			UE_LOG(LogPuffersDestruction, Display, TEXT("%s"), *D->Describe());
		}
	}));

static FAutoConsoleCommandWithWorldAndArgs GPuffersDestructionHit(
	TEXT("puffers.Destruction.Hit"),
	TEXT("puffers.Destruction.Hit [damage=200]: damage whatever the camera is looking at (testing)."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
		if (!PC || !PC->PlayerCameraManager)
		{
			return;
		}
		const float Damage = Args.Num() ? FCString::Atof(*Args[0]) : 200.f;
		const FVector From = PC->PlayerCameraManager->GetCameraLocation();
		const FVector To = From + PC->PlayerCameraManager->GetCameraRotation().Vector() * 10000.f;
		FHitResult Hit;
		FCollisionQueryParams Q(TEXT("PuffersDestructionHit"), true, PC->GetPawn());
		if (World->LineTraceSingleByChannel(Hit, From, To, ECC_Visibility, Q) && Hit.GetActor())
		{
			if (UPuffersDestructibleComponent* D = Hit.GetActor()->FindComponentByClass<UPuffersDestructibleComponent>())
			{
				const float Strain = D->ApplyDestructionDamage(Damage, Hit.ImpactPoint, PC);
				UE_LOG(LogPuffersDestruction, Display, TEXT("Hit %s for %.0f (strain %.0f, health left %.0f)"), *Hit.GetActor()->GetName(), Damage, Strain, D->Health);
				return;
			}
			UE_LOG(LogPuffersDestruction, Display, TEXT("%s has no PuffersDestructible component"), *Hit.GetActor()->GetName());
		}
	}));
