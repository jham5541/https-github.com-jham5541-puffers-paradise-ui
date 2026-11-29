// Editor-only: turns Content/Data/World/Islands/Generated into level content.
//   - One Landscape per island (and one for the Puff Keys chain) imported from the 16-bit heightmap, placed at
//     sea level on the world map's coordinates. The lot pads and road beds are already terraced into it.
//   - One APuffersBuildZone per lot (ZoneId = LotId), sized to the lot and sitting on its pad, tagged
//     PCG_Exclude so the PCG outskirts graphs keep lots clear.
//   - Marker actors for every pier and footbridge (tag IslandPier / IslandBridge) for the Python dressing step
//     (Scripts/islands/dress_islands.py) that adds water islands, PCG, pier and bridge meshes.
// Console (editor world): puffers.Islands.Build [IslandId] [rebuild]
// Everything it spawns is tagged Island_<Id> and labelled under the Islands/<Id> outliner folder, so a rebuild
// deletes and replaces only island content.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "PuffersIslandBuilder.generated.h"

struct FPuffersIsland;

UCLASS()
class PUFFERSCLUB_API UPuffersIslandBuilder : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	// Builds every island (IslandId = None) or one. With bRebuild, removes that island's old content first.
	// Returns the number of islands built.
	UFUNCTION(BlueprintCallable, Category = "Puffers|Islands", meta = (WorldContext = "WorldContext", DevelopmentOnly))
	static int32 BuildIslands(UObject* WorldContext, FName IslandId, bool bRebuild = true);

	// Removes everything tagged Island_<Id> (or every island's content for None).
	UFUNCTION(BlueprintCallable, Category = "Puffers|Islands", meta = (WorldContext = "WorldContext", DevelopmentOnly))
	static int32 ClearIslands(UObject* WorldContext, FName IslandId);

	// Reads a 16-bit greyscale PNG. Exposed for tests.
	static bool LoadHeightmap(const FString& Path, int32 ExpectedX, int32 ExpectedY, TArray<uint16>& OutData, FString& OutError);

	// Optional landscape material (soft path), from Islands.json "LandscapeMaterial".
	static FString LandscapeMaterialPath();

#if WITH_EDITOR
private:
	static bool BuildOne(UWorld* World, const FPuffersIsland& Island, const FVector2D& OriginOnMapM, float SeaLevelCm, FString& OutError);
#endif
};
