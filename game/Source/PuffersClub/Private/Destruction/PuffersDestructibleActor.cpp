#include "Destruction/PuffersDestructibleActor.h"
#include "Destruction/PuffersDestructibleComponent.h"
#include "GeometryCollection/GeometryCollectionComponent.h"
#include "GeometryCollection/GeometryCollectionObject.h"
#include "Engine/StaticMesh.h"

#if WITH_EDITOR
#include "AssetRegistry/AssetRegistryModule.h"
#include "GeometryCollection/GeometryCollection.h"
#include "GeometryCollection/GeometryCollectionClusteringUtility.h"
#include "GeometryCollection/GeometryCollectionConversion.h"
#include "Materials/MaterialInterface.h"
#include "UObject/Package.h"
#endif

APuffersDestructibleActor::APuffersDestructibleActor(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	Destructible = CreateDefaultSubobject<UPuffersDestructibleComponent>(TEXT("Destructible"));
	bReplicates = true;
	if (UGeometryCollectionComponent* GC = GetGeometryCollectionComponent())
	{
		GC->SetIsReplicated(true);
		GC->SetNotifyRigidBodyCollision(true);
	}
}

FName APuffersDestructibleActor::ProfileFromAssetName(const FString& AssetName)
{
	FString Left, Right;
	return AssetName.Split(TEXT("__"), &Left, &Right, ESearchCase::CaseSensitive, ESearchDir::FromEnd) && !Right.IsEmpty() ? FName(*Right) : NAME_None;
}

void APuffersDestructibleActor::SyncProfileFromAsset()
{
	const UGeometryCollectionComponent* GC = GetGeometryCollectionComponent();
	const UGeometryCollection* Rest = GC ? GC->GetRestCollection() : nullptr;
	const FName FromName = Rest ? ProfileFromAssetName(Rest->GetName()) : NAME_None;
	if (Destructible && !FromName.IsNone())
	{
		Destructible->ProfileId = FromName;
	}
}

void APuffersDestructibleActor::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	SyncProfileFromAsset();
}

void APuffersDestructibleActor::PreInitializeComponents()
{
	SyncProfileFromAsset();
	Super::PreInitializeComponents();
}

UGeometryCollection* UPuffersDestructionEditorLibrary::MakeGeometryCollection(const TArray<UStaticMesh*>& Pieces, const FString& PackagePath, const FString& AssetName)
{
#if WITH_EDITOR
	if (Pieces.Num() == 0)
	{
		return nullptr;
	}
	UPackage* Package = CreatePackage(*(PackagePath / AssetName));
	UGeometryCollection* Asset = NewObject<UGeometryCollection>(Package, *AssetName, RF_Public | RF_Standalone | RF_Transactional);
	for (const UStaticMesh* Mesh : Pieces)
	{
		if (!Mesh)
		{
			continue;
		}
		TArray<UMaterialInterface*> Materials;
		for (const FStaticMaterial& M : Mesh->GetStaticMaterials())
		{
			Materials.Add(M.MaterialInterface);
		}
		// Pieces keep the pivots Blender exported them with (Cell Fracture keeps world placement), so identity.
		FGeometryCollectionEngineConversion::AppendStaticMesh(Mesh, Materials, FTransform::Identity, Asset);
	}
	if (TSharedPtr<FGeometryCollection> Collection = Asset->GetGeometryCollection())
	{
		if (Pieces.Num() > 1)
		{
			FGeometryCollectionClusteringUtility::ClusterAllBonesUnderNewRoot(Collection.Get());
		}
	}
	Asset->InitializeMaterials();
	Asset->InvalidateCollection();
	Asset->RebuildRenderData();
	Asset->MarkPackageDirty();
	FAssetRegistryModule::AssetCreated(Asset);
	return Asset;
#else
	return nullptr;
#endif
}
