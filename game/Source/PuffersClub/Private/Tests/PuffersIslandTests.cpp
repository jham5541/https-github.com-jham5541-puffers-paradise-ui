// Island tests: the shipped island data, lot lookups, footprints and the career plot hookup.
// Run: Session Frontend > Automation > Puffers.Islands, or -ExecCmds="Automation RunTests Puffers.Islands"

#include "Misc/AutomationTest.h"
#include "World/PuffersIslandRules.h"
#include "Career/PuffersHousingTypes.h"

#if WITH_DEV_AUTOMATION_TESTS

#define PUFFERS_ISLAND_TEST_FLAGS (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

namespace
{
	const TCHAR* MiniIslands = TEXT(R"({"cellM":20,"worldOriginMapM":[10000,8000],
		"islands":[{"id":"Test","name":"Test Isle","size":"Small","county":"coast","biome":"Tropical","peakM":20,"areaKm2":0.01,
			"centerMapM":[150,150],"access":["Boat"],"notes":"",
			"parts":[{"part":0,"areaKm2":0.09,"outlineMapM":[0,0,300,0,300,300,0,300]}]}],
		"bridges":[{"id":"B1","name":"Bridge 1","pointsMapM":[0,0,100,100]}],
		"ferries":[{"id":"F1","from":"Pier","to":"Test","pierMapM":[1,2],"dockMapM":[3,4]}]})");
	const TCHAR* MiniLots = TEXT(R"({"lots":[
		{"lotId":"ISL_Test_0001","islandId":"Test","cell":[2,2],"size":[2,3],"cls":"Home","waterfront":true,"town":false,"price":9000,"fee":"$4.99 / month","uses":["Home","GARAGE"]},
		{"lotId":"ISL_Test_0002","islandId":"Test","cell":[5,2],"size":[4,4],"cls":"Villa","waterfront":false,"town":true,"price":20000,"fee":"$7.99 / month","uses":["Home","NIGHTCLUB"]}]})");

	bool LoadMini(FPuffersIslandDataSet& D)
	{
		FString Err;
		const bool bOk = FPuffersIslandRules::ParseIslands(MiniIslands, D, Err) && FPuffersIslandRules::ParseLots(MiniLots, D, Err);
		D.RebuildIndex();
		return bOk;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPuffersIslandParseTest, "Puffers.Islands.Parse", PUFFERS_ISLAND_TEST_FLAGS)
bool FPuffersIslandParseTest::RunTest(const FString&)
{
	FPuffersIslandDataSet D;
	TestTrue(TEXT("parses"), LoadMini(D));
	TestEqual(TEXT("one island"), D.Islands.Num(), 1);
	TestEqual(TEXT("county is career style"), D.Islands[0].CountyId, FName(TEXT("Coast")));
	TestEqual(TEXT("outline points"), D.Islands[0].Parts[0].Outline.Num(), 4);
	TestEqual(TEXT("two lots"), D.Lots.Num(), 2);
	TestEqual(TEXT("lot count on island"), D.Islands[0].LotCount, 2);
	TestEqual(TEXT("cells"), D.Lots[0].Cells, 6);
	TestEqual(TEXT("bridge"), D.Bridges.Num(), 1);
	TestEqual(TEXT("ferry pier"), D.Ferries[0].PierMapM, FVector2D(1, 2));
	FString Err;
	FPuffersIslandDataSet Bad;
	TestFalse(TEXT("bad json fails"), FPuffersIslandRules::ParseIslands(TEXT("{nope"), Bad, Err));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPuffersIslandLookupTest, "Puffers.Islands.Lookup", PUFFERS_ISLAND_TEST_FLAGS)
bool FPuffersIslandLookupTest::RunTest(const FString&)
{
	FPuffersIslandDataSet D;
	LoadMini(D);
	TestEqual(TEXT("cell of 45,61"), FPuffersIslandRules::CellAt(FVector2D(45, 61)), FIntPoint(2, 3));
	TestEqual(TEXT("negative cells floor"), FPuffersIslandRules::CellAt(FVector2D(-1, -21)), FIntPoint(-1, -2));
	TestEqual(TEXT("on the island"), FPuffersIslandRules::FindIslandAt(D, FVector2D(150, 150)), 0);
	TestEqual(TEXT("in the water"), FPuffersIslandRules::FindIslandAt(D, FVector2D(400, 150)), (int32)INDEX_NONE);
	const FPuffersIslandLot* A = FPuffersIslandRules::FindLotAt(D, FVector2D(50, 90));
	TestTrue(TEXT("lot 1 under point"), A && A->LotId == FName(TEXT("ISL_Test_0001")));
	TestNull(TEXT("street between lots"), FPuffersIslandRules::FindLotAt(D, FVector2D(90, 50)));
	TestTrue(TEXT("footprint fits"), FPuffersIslandRules::IsFootprintOnLot(D, TEXT("ISL_Test_0001"), FBox2D(FVector2D(42, 42), FVector2D(78, 98))));
	TestFalse(TEXT("footprint spills over"), FPuffersIslandRules::IsFootprintOnLot(D, TEXT("ISL_Test_0001"), FBox2D(FVector2D(42, 42), FVector2D(90, 98))));
	// map <-> world: Downtown Central Station (10000, 8000) is the world origin
	const FVector W = FPuffersIslandRules::MapToWorld(FVector2D(19450, 13550), D.WorldOriginMapM);
	TestEqual(TEXT("world X"), W.X, 945000.0);
	TestEqual(TEXT("round trip"), FPuffersIslandRules::WorldToMap(W, D.WorldOriginMapM), FVector2D(19450, 13550));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPuffersIslandPlotTest, "Puffers.Islands.Plots", PUFFERS_ISLAND_TEST_FLAGS)
bool FPuffersIslandPlotTest::RunTest(const FString&)
{
	FPuffersIslandDataSet D;
	LoadMini(D);
	const FPuffersPlotListing P = FPuffersIslandRules::MakePlotListing(D, D.Lots[1]);
	TestEqual(TEXT("plot id is lot id"), P.PlotId, FName(TEXT("ISL_Test_0002")));
	TestEqual(TEXT("build zone lot"), P.BuildZoneLotId, FName(TEXT("ISL_Test_0002")));
	TestEqual(TEXT("county"), P.CountyId, FName(TEXT("Coast")));
	TestEqual(TEXT("price"), P.Price, 20000);
	TestEqual(TEXT("16 cells -> 6 buildings"), P.MaxBuildings, 6);
	TestTrue(TEXT("town lot allows nightclub"), P.AllowedUses.Contains(FName(TEXT("NIGHTCLUB"))));
	TArray<FPuffersPlotListing> Plots;
	Plots.Add(P);
	TestEqual(TEXT("append skips existing"), FPuffersIslandRules::AppendPlotListings(D, Plots), 1);
	TestEqual(TEXT("two plots"), Plots.Num(), 2);
	TestEqual(TEXT("2 cells -> 2 buildings, like the mainland"), FPuffersIslandRules::MaxBuildingsForCells(2), 2);
	TestEqual(TEXT("4 cells -> 3 buildings, like the mainland"), FPuffersIslandRules::MaxBuildingsForCells(4), 3);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPuffersIslandShippedDataTest, "Puffers.Islands.ShippedData", PUFFERS_ISLAND_TEST_FLAGS)
bool FPuffersIslandShippedDataTest::RunTest(const FString&)
{
	FPuffersIslandDataSet D;
	FString Err;
	if (!TestTrue(TEXT("loads Content/Data/World/Islands"), FPuffersIslandRules::LoadFromContent(D, Err)))
	{
		AddError(Err);
		return false;
	}
	TestEqual(TEXT("5 islands + the Puff Keys"), D.Islands.Num(), 6);
	const FPuffersIsland* Keys = D.Islands.FindByPredicate([](const FPuffersIsland& I) { return I.Id == FName(TEXT("PuffKeys")); });
	TestTrue(TEXT("Puff Keys is a chain of 9"), Keys && Keys->Parts.Num() == 9);
	TestEqual(TEXT("a bridge per key"), D.Bridges.Num(), 9);
	TSet<float> Areas;
	for (const FPuffersIsland& I : D.Islands)
	{
		TestTrue(*FString::Printf(TEXT("%s has lots"), *I.Id.ToString()), I.LotCount > 0);
		TestTrue(*FString::Printf(TEXT("%s is in the 22x16 km box"), *I.Id.ToString()),
			I.CenterMapM.X > 0 && I.CenterMapM.X < 22000 && I.CenterMapM.Y > 0 && I.CenterMapM.Y < 16000);
		Areas.Add(FMath::RoundToFloat(I.AreaKm2 * 10.f));
	}
	TestEqual(TEXT("all different sizes"), Areas.Num(), D.Islands.Num());
	TestTrue(TEXT("over 2,000 lots"), D.Lots.Num() > 2000);
	const TArray<FString> Problems = FPuffersIslandRules::Validate(D);
	for (int32 i = 0; i < FMath::Min(Problems.Num(), 10); ++i)
	{
		AddError(Problems[i]);
	}
	TestEqual(TEXT("no lot problems"), Problems.Num(), 0);
	return true;
}

#endif
