// Pure island logic (no world needed), used by UPuffersIslandSubsystem and the Puffers.Islands tests.

#pragma once

#include "CoreMinimal.h"
#include "World/PuffersIslandTypes.h"

struct FPuffersPlotListing;

struct PUFFERSCLUB_API FPuffersIslandRules
{
	// Parse Islands.json / IslandLots.json text. Returns false and fills OutError on bad JSON.
	static bool ParseIslands(const FString& Json, FPuffersIslandDataSet& Out, FString& OutError);
	static bool ParseLots(const FString& Json, FPuffersIslandDataSet& Out, FString& OutError);

	// Loads both files from Content/Data/World/Islands and rebuilds the index.
	static bool LoadFromContent(FPuffersIslandDataSet& Out, FString& OutError);

	static FIntPoint CellAt(const FVector2D& MapM, double CellM = 20.0);

	// Map meters <-> Unreal world cm (Downtown Central Station is the world origin, sea level Z = 0).
	static FVector2D WorldToMap(const FVector& World, const FVector2D& OriginMapM);
	static FVector MapToWorld(const FVector2D& MapM, const FVector2D& OriginMapM, double Z = 0.0);

	// Island (and part) whose shoreline contains the point, or INDEX_NONE.
	static int32 FindIslandAt(const FPuffersIslandDataSet& Data, const FVector2D& MapM, int32* OutPart = nullptr);

	// Lot covering the point, or nullptr.
	static const FPuffersIslandLot* FindLotAt(const FPuffersIslandDataSet& Data, const FVector2D& MapM);
	static const FPuffersIslandLot* FindLot(const FPuffersIslandDataSet& Data, FName LotId);

	// A footprint (map m) is buildable on a lot when it sits fully inside that lot's cells.
	static bool IsFootprintOnLot(const FPuffersIslandDataSet& Data, FName LotId, const FBox2D& FootprintMapM);

	// The career/housing plot listing for an island lot (PlotId = LotId, BuildZoneLotId = LotId).
	static FPuffersPlotListing MakePlotListing(const FPuffersIslandDataSet& Data, const FPuffersIslandLot& Lot);

	// Appends every island lot to a plot list, skipping ids already there. Returns how many were added.
	static int32 AppendPlotListings(const FPuffersIslandDataSet& Data, TArray<FPuffersPlotListing>& InOutPlots);

	// Max buildings by lot size, matching the mainland plots (2 cells -> 2, 4 -> 3, ...).
	static int32 MaxBuildingsForCells(int32 Cells);

	// Data sanity: lots inside their island, no two lots share a cell, ids unique. Returns problems (empty = good).
	static TArray<FString> Validate(const FPuffersIslandDataSet& Data);
};
