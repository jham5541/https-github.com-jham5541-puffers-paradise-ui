#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "World/PuffersIslandBuilder.h"
#include "World/PuffersIslandSubsystem.h"
#include "World/PuffersIslandTypes.h"
#include "Destruction/PuffersDestructionTypes.h"
#include "Cloth/PuffersClothComponent.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	bool LoadIslands(FAutomationTestBase& Test, TArray<FPuffersIsland>& Out)
	{
		FString Json, Error;
		float Sea = 0.f, Cell = 0.f;
		if (!FFileHelper::LoadFileToString(Json, *UPuffersIslandSubsystem::LotsJsonPath()))
		{
			Test.AddError(TEXT("IslandLots.json missing; run Scripts/islands/make_islands.py"));
			return false;
		}
		const bool bOk = PuffersIslands::ParseLotsJson(Json, Out, Sea, Cell, Error);
		Test.TestTrue(FString::Printf(TEXT("parses (%s)"), *Error), bOk);
		Test.TestEqual(TEXT("20 m cells"), Cell, 20.f);
		return bOk;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPuffersIslandDataTest, "Puffers.Islands.Data",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPuffersIslandDataTest::RunTest(const FString&)
{
	TArray<FPuffersIsland> Islands;
	if (!LoadIslands(*this, Islands))
	{
		return false;
	}
	int32 NumIslands = 0, NumChains = 0;
	TSet<FName> LotIds;
	TSet<FIntPoint> Cells;
	TSet<float> Sizes;
	for (const FPuffersIsland& I : Islands)
	{
		(I.Kind == TEXT("Chain") ? NumChains : NumIslands)++;
		Sizes.Add(I.LandKm2);
		TestTrue(FString::Printf(TEXT("%s has lots"), *I.Id.ToString()), I.Lots.Num() > 0);
		TestTrue(TEXT("has a pier"), I.Piers.Num() > 0);
		TestEqual(TEXT("landscape X = components*quads+1"), I.Landscape.Resolution.X, I.Landscape.Components.X * I.Landscape.QuadsPerComponent + 1);
		TestEqual(TEXT("landscape Y = components*quads+1"), I.Landscape.Resolution.Y, I.Landscape.Components.Y * I.Landscape.QuadsPerComponent + 1);
		for (const FPuffersIslandLot& L : I.Lots)
		{
			TestFalse(FString::Printf(TEXT("lot id %s unique"), *L.LotId.ToString()), LotIds.Contains(L.LotId));
			LotIds.Add(L.LotId);
			TestTrue(TEXT("lot on 20 m grid"), FMath::IsNearlyZero(FMath::Fmod(L.MinM.X, 20.0)) && FMath::IsNearlyZero(FMath::Fmod(L.MinM.Y, 20.0)));
			const int32 W = FMath::RoundToInt((L.MaxM.X - L.MinM.X) / 20.0), H = FMath::RoundToInt((L.MaxM.Y - L.MinM.Y) / 20.0);
			TestEqual(TEXT("cells match rect"), W * H, L.Cells);
			TestTrue(TEXT("pad above sea"), L.PadHeightM > 1.f);
			for (int32 y = 0; y < H; ++y)
			{
				for (int32 x = 0; x < W; ++x)
				{
					const FIntPoint C = PuffersIslands::CellOf(L.MinM + FVector2D(x * 20 + 10, y * 20 + 10), 20.f);
					TestFalse(TEXT("lots don't overlap"), Cells.Contains(C));
					Cells.Add(C);
				}
			}
		}
	}
	TestEqual(TEXT("five islands"), NumIslands, 5);
	TestEqual(TEXT("one island chain"), NumChains, 1);
	TestEqual(TEXT("all different sizes"), Sizes.Num(), Islands.Num());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPuffersIslandMathTest, "Puffers.Islands.Math",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPuffersIslandMathTest::RunTest(const FString&)
{
	const FVector2D Origin(10000, 8000);
	const FVector W = PuffersIslands::MapToWorld(FVector2D(20000, 2500), Origin, 0.f);
	TestEqual(TEXT("east is +X"), W.X, 1000000.0);
	TestEqual(TEXT("north is -Y"), W.Y, -550000.0);
	TestTrue(TEXT("round trip"), PuffersIslands::WorldToMap(W, Origin).Equals(FVector2D(20000, 2500), 0.01));
	TestEqual(TEXT("cell"), PuffersIslands::CellOf(FVector2D(39.9, 40.0), 20.f), FIntPoint(1, 2));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPuffersIslandHeightmapTest, "Puffers.Islands.Heightmap",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPuffersIslandHeightmapTest::RunTest(const FString&)
{
	TArray<FPuffersIsland> Islands;
	if (!LoadIslands(*this, Islands))
	{
		return false;
	}
	const FString Dir = FPaths::ProjectContentDir() / TEXT("Data/World/Islands");
	for (const FPuffersIsland& I : Islands)
	{
		TArray<uint16> H;
		FString Error;
		const bool bOk = UPuffersIslandBuilder::LoadHeightmap(Dir / I.Landscape.Heightmap, I.Landscape.Resolution.X, I.Landscape.Resolution.Y, H, Error);
		TestTrue(FString::Printf(TEXT("%s heightmap loads (%s)"), *I.Id.ToString(), *Error), bOk);
		if (bOk)
		{
			// Corners are open sea (below 32768), and some of it is land.
			TestTrue(TEXT("corner under water"), H[0] < 32768);
			TestTrue(TEXT("has land"), FMath::Max(H) > 32768 + 128);
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPuffersDestructionRulesTest, "Puffers.Destruction.Rules",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPuffersDestructionRulesTest::RunTest(const FString&)
{
	FPuffersDestructionProfile Concrete;
	Concrete.MinDamage = 40.f;
	Concrete.StrainPerDamage = 1000.f;
	TestEqual(TEXT("bullet doesn't chip concrete"), PuffersDestruction::StrainForDamage(Concrete, 20.f), 0.f);
	TestEqual(TEXT("explosion does"), PuffersDestruction::StrainForDamage(Concrete, 100.f), 100000.f);
	FPuffersDestructionConfig C;
	TestEqual(TEXT("light bump does nothing"), PuffersDestruction::DamageFromImpulse(C, 10.f * 100000.f), 0.f);
	TestTrue(TEXT("hard crash does damage"), PuffersDestruction::DamageFromImpulse(C, 40.f * 100000.f) > 0.f);
	FPuffersDestructionTier& Medium = C.Tiers.AddDefaulted_GetRef();
	Medium.Tier = TEXT("Medium");
	Medium.MaxBrokenActors = 16;
	TestEqual(TEXT("unknown tier falls back to Medium"), PuffersDestruction::TierFor(C, TEXT("Potato")).MaxBrokenActors, 16);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPuffersClothRulesTest, "Puffers.Cloth.Rules",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPuffersClothRulesTest::RunTest(const FString&)
{
	const FPuffersClothPreset* Flag = PuffersCloth::FindPreset(TEXT("Flag"));
	const FPuffersClothPreset* Rug = PuffersCloth::FindPreset(TEXT("Rug"));
	if (!TestNotNull(TEXT("Flag preset"), Flag) || !TestNotNull(TEXT("Rug preset"), Rug))
	{
		return false;
	}
	TestEqual(TEXT("rugs never simulate"), PuffersCloth::SimDistanceCm(*Rug, TEXT("Ultra")), 0.f);
	TestTrue(TEXT("flags simulate farther on Ultra than Low"), PuffersCloth::SimDistanceCm(*Flag, TEXT("Ultra")) > PuffersCloth::SimDistanceCm(*Flag, TEXT("Low")));
	const FVector Wind = PuffersCloth::ClothWind(FVector(1, 0, 0), 4.f, 0.f, *Flag, 0.f, 0.0);
	TestTrue(TEXT("wind blows downwind"), Wind.X > 0.f && FMath::IsNearlyZero(Wind.Y));
	TestTrue(TEXT("flag scale applied (cm/s)"), FMath::IsNearlyEqual(Wind.X, 4.f * 100.f * Flag->WindScale, 1.f));
	return true;
}

#endif
