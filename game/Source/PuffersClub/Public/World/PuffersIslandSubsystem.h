// Islands: the 5 ocean islands and the Puff Keys chain, and their buyable lots.
//
// Loads Content/Data/World/Islands (made by Scripts/world/make_islands.py) and answers:
//   which island / lot is at a world location, is a build footprint on a lot, the plot listing for a lot.
// Island lots are also added to the career housing plots at load (PlotId = lot id), so buying, building,
// fees, forced sales and raids work the same on the islands as on the outskirts.
//
// Console:  puffers.Islands.Info            counts per island
//           puffers.Islands.Here            island and lot under the player
//           puffers.Islands.Validate        checks every lot sits on its island with no overlaps

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "World/PuffersIslandTypes.h"
#include "Career/PuffersHousingTypes.h"
#include "PuffersIslandSubsystem.generated.h"

UCLASS()
class PUFFERSCLUB_API UPuffersIslandSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	UFUNCTION(BlueprintCallable, Category = "Puffers|Islands")
	bool Reload();

	const FPuffersIslandDataSet& GetData() const { return Data; }

	UFUNCTION(BlueprintPure, Category = "Puffers|Islands")
	TArray<FPuffersIsland> GetIslands() const { return Data.Islands; }

	UFUNCTION(BlueprintPure, Category = "Puffers|Islands")
	int32 GetLotCount() const { return Data.Lots.Num(); }

	// Island under a world location. False in open water or on the mainland.
	UFUNCTION(BlueprintPure, Category = "Puffers|Islands")
	bool GetIslandAt(const FVector& WorldLocation, FPuffersIsland& OutIsland) const;

	// Lot under a world location. False on beaches, streets, parks and off the islands.
	UFUNCTION(BlueprintPure, Category = "Puffers|Islands")
	bool GetLotAt(const FVector& WorldLocation, FPuffersIslandLot& OutLot) const;

	UFUNCTION(BlueprintPure, Category = "Puffers|Islands")
	bool GetLot(FName LotId, FPuffersIslandLot& OutLot) const;

	UFUNCTION(BlueprintPure, Category = "Puffers|Islands")
	TArray<FPuffersIslandLot> GetLotsOnIsland(FName IslandId) const;

	// World-space center of a lot at sea level (trace down for the ground).
	UFUNCTION(BlueprintPure, Category = "Puffers|Islands")
	FVector GetLotCenterWorld(FName LotId) const;

	// True when a world-space footprint box (XY) fits inside the lot. The UGC build check calls this for island lots.
	UFUNCTION(BlueprintPure, Category = "Puffers|Islands")
	bool IsFootprintOnLot(FName LotId, const FVector& WorldMin, const FVector& WorldMax) const;

	UFUNCTION(BlueprintPure, Category = "Puffers|Islands")
	bool MakePlotListing(FName LotId, FPuffersPlotListing& OutListing) const;

	UFUNCTION(BlueprintPure, Category = "Puffers|Islands")
	static bool IsIslandLotId(FName PlotId);

private:
	FPuffersIslandDataSet Data;
	TArray<IConsoleObject*> ConsoleCommands;
};
