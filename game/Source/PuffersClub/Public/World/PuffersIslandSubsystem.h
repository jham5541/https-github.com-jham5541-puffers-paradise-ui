// Runtime side of the ocean islands: which island and lot a point is on, lot lookups for the land market,
// and pier positions for ferries and fast travel. The editor builder (UPuffersIslandBuilder) turns the same
// data into Landscapes and build zones.
// Console: puffers.Islands.Info, puffers.Islands.Goto <IslandId|LotId>

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "World/PuffersIslandTypes.h"
#include "PuffersIslandSubsystem.generated.h"

UCLASS()
class PUFFERSCLUB_API UPuffersIslandSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override { return true; }

	UFUNCTION(BlueprintCallable, Category = "Puffers|Islands")
	bool Reload();

	UFUNCTION(BlueprintPure, Category = "Puffers|Islands")
	const TArray<FPuffersIsland>& GetIslands() const { return Islands; }

	const FPuffersIsland* FindIsland(FName IslandId) const;
	const FPuffersIslandLot* FindLot(FName LotId) const;

	// Lot under a world location (any height), or nullptr.
	const FPuffersIslandLot* FindLotAt(const FVector& WorldLocation) const;

	UFUNCTION(BlueprintPure, Category = "Puffers|Islands")
	bool GetLotAt(const FVector& WorldLocation, FPuffersIslandLot& OutLot) const;

	UFUNCTION(BlueprintPure, Category = "Puffers|Islands")
	bool GetLot(FName LotId, FPuffersIslandLot& OutLot) const;

	// Island whose coastline contains the point (NAME_None at sea or on the mainland).
	UFUNCTION(BlueprintPure, Category = "Puffers|Islands")
	FName GetIslandAt(const FVector& WorldLocation) const;

	// Centre of a lot's pad in world space (Z = pad height).
	UFUNCTION(BlueprintPure, Category = "Puffers|Islands")
	FVector GetLotWorldCenter(FName LotId) const;

	// Where the island's first pier meets the shore, in world space.
	UFUNCTION(BlueprintPure, Category = "Puffers|Islands")
	FVector GetPierWorldLocation(FName IslandId) const;

	FVector MapToWorld(const FVector2D& MapM, float HeightM = 0.f) const;
	FVector2D WorldToMap(const FVector& World) const;

	float GetSeaLevelCm() const { return SeaLevelCm; }
	float GetCellM() const { return CellM; }
	FVector2D GetOriginOnMapM() const { return OriginOnMapM; }

	FString Describe() const;

	static FString LotsJsonPath();

private:
	void LoadMapOrigin();

	TArray<FPuffersIsland> Islands;
	TMap<FName, FIntPoint> LotIndex;       // LotId -> (island, lot)
	TMap<FIntPoint, FIntPoint> CellIndex;  // 20 m cell -> (island, lot)
	FVector2D OriginOnMapM = FVector2D(10000.0, 8000.0);
	float SeaLevelCm = 0.f;
	float CellM = 20.f;
};
