// A breakable world object: a Geometry Collection with UPuffersDestructibleComponent already on it.
// Drop a GC_<Name>__<Profile> asset (made by Scripts/blender_pipeline/process_blender_imports.py) into the
// level and it becomes one of these; the "__<Profile>" suffix picks the Destruction.json profile.

#pragma once

#include "CoreMinimal.h"
#include "GeometryCollection/GeometryCollectionActor.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "PuffersDestructibleActor.generated.h"

class UPuffersDestructibleComponent;
class UGeometryCollection;
class UStaticMesh;

UCLASS()
class PUFFERSCLUB_API APuffersDestructibleActor : public AGeometryCollectionActor
{
	GENERATED_BODY()

public:
	APuffersDestructibleActor(const FObjectInitializer& ObjectInitializer);

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Destruction")
	TObjectPtr<UPuffersDestructibleComponent> Destructible;

	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void PreInitializeComponents() override;

	// "GC_Crate__Wood" -> "Wood". NAME_None without a suffix.
	static FName ProfileFromAssetName(const FString& AssetName);

private:
	void SyncProfileFromAsset();
};

// Editor helpers the Blender import script calls through Python (unreal.PuffersDestructionEditorLibrary).
UCLASS()
class PUFFERSCLUB_API UPuffersDestructionEditorLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	// Builds a Geometry Collection asset at PackagePath/AssetName from static meshes. Pass the pieces Blender's
	// Cell Fracture made (one transform per piece, clustered under one root) or a single whole mesh (then
	// fracture it in Fracture mode). Returns the new asset or nullptr. Editor only.
	UFUNCTION(BlueprintCallable, Category = "Puffers|Destruction", meta = (DevelopmentOnly))
	static UGeometryCollection* MakeGeometryCollection(const TArray<UStaticMesh*>& Pieces, const FString& PackagePath, const FString& AssetName);
};
