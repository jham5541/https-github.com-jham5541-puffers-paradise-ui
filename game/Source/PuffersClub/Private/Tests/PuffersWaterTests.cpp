// Underwater world: data files, depth math (and parity with Scripts/water/bathymetry.py), seabed biomes,
// species picking, schooling and breath. Filter "Puffers.Water".

#include "Misc/AutomationTest.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Water/PuffersWaterRules.h"
#include "Water/PuffersWaterTypes.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace PuffersWaterTests
{
	bool LoadCatalog(FPuffersWaterCatalog& Out, FAutomationTestBase& Test)
	{
		FString Json, Error;
		if (!PuffersWater::LoadDataFile(TEXT("WaterBodies.json"), Json) || !Out.LoadFromString(Json, Error))
		{
			Test.AddError(FString::Printf(TEXT("WaterBodies.json didn't load: %s"), *Error));
			return false;
		}
		return true;
	}

	FPuffersWaterBody Square(double Size, const FPuffersDepthProfile& Profile)
	{
		FPuffersWaterBody B;
		B.Id = TEXT("Square");
		B.Kind = EPuffersWaterKind::Lake;
		B.Profile = Profile;
		B.Rings.Add({ FVector2D(0, 0), FVector2D(Size, 0), FVector2D(Size, Size), FVector2D(0, Size) });
		B.ComputeBounds();
		return B;
	}

	FPuffersSeaSpecies Species(FName Id, EPuffersWaterType Water, EPuffersWaterKind Kind, double MinD, double MaxD)
	{
		FPuffersSeaSpecies S;
		S.Id = Id;
		S.Water = { Water };
		S.Kinds = { Kind };
		S.DepthM = FVector2D(MinD, MaxD);
		S.Mesh = FSoftObjectPath(TEXT("/Game/Test/SM_Fish.SM_Fish"));
		return S;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPuffersWaterDataTest, "Puffers.Water.DataFiles",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPuffersWaterDataTest::RunTest(const FString&)
{
	using namespace PuffersWaterTests;
	FPuffersWaterCatalog Catalog;
	if (!LoadCatalog(Catalog, *this))
	{
		return false;
	}
	TSet<EPuffersWaterKind> Kinds;
	for (const FPuffersWaterBody& B : Catalog.Bodies)
	{
		Kinds.Add(B.Kind);
		TestTrue(FString::Printf(TEXT("%s has a depth profile"), *B.Id.ToString()), B.Profile.MaxDepthM > 0.0);
		TestTrue(FString::Printf(TEXT("%s has bounds"), *B.Id.ToString()), B.Bounds.bIsValid);
	}
	TestTrue(TEXT("ocean"), Kinds.Contains(EPuffersWaterKind::Ocean));
	TestTrue(TEXT("lakes"), Kinds.Contains(EPuffersWaterKind::Lake));
	TestTrue(TEXT("river"), Kinds.Contains(EPuffersWaterKind::River));
	TestTrue(TEXT("ponds"), Kinds.Contains(EPuffersWaterKind::Pond));

	FString Json, Error;
	FPuffersSeabedConfig Seabed;
	TestTrue(TEXT("Seabed.json loads"), PuffersWater::LoadDataFile(TEXT("Seabed.json"), Json) && Seabed.LoadFromString(Json, Error));
	FPuffersSeaLifeConfig Life;
	TestTrue(TEXT("SeaLife.json loads"), PuffersWater::LoadDataFile(TEXT("SeaLife.json"), Json) && Life.LoadFromString(Json, Error));
	FPuffersSwimConfig Swim;
	TestTrue(TEXT("Swim.json loads"), PuffersWater::LoadDataFile(TEXT("Swim.json"), Json) && Swim.LoadFromString(Json, Error));

	// Every rule's biome exists, and every kind of water has a biome at every depth.
	for (const FPuffersSeabedRule& R : Seabed.Rules)
	{
		TestTrue(FString::Printf(TEXT("biome %s is defined"), *R.Biome.ToString()), Seabed.Biomes.Contains(R.Biome));
	}
	for (EPuffersWaterKind K : { EPuffersWaterKind::Ocean, EPuffersWaterKind::Lake, EPuffersWaterKind::River, EPuffersWaterKind::Pond })
	{
		for (double D : { 0.5, 5.0, 50.0, 200.0 })
		{
			TestFalse(FString::Printf(TEXT("%s at %.0f m has a biome"), *PuffersWater::KindName(K), D), FPuffersSeabedRules::PickBiome(Seabed, K, D, nullptr).IsNone());
		}
	}

	// Every body of water has something that can live in it (ignoring whether the Fab model is in yet).
	for (const FPuffersWaterBody& B : Catalog.Bodies)
	{
		FPuffersSeaLifeContext C;
		C.WaterType = B.WaterType;
		C.Kind = B.Kind;
		C.DepthM = 1.0;
		C.WaterDepthM = 3.0;
		C.ShoreM = 20.0;
		C.Biome = FPuffersSeabedRules::PickBiome(Seabed, B.Kind, 3.0, nullptr);
		C.bRequireAsset = false;
		TestNotEqual(FString::Printf(TEXT("%s has sea life"), *B.Id.ToString()), FPuffersSeaLifeRules::Pick(Life.Species, C, 0.5), static_cast<int32>(INDEX_NONE));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPuffersWaterGoldenTest, "Puffers.Water.GoldenParity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPuffersWaterGoldenTest::RunTest(const FString&)
{
	using namespace PuffersWaterTests;
	FPuffersWaterCatalog Catalog;
	if (!LoadCatalog(Catalog, *this))
	{
		return false;
	}
	FString Json;
	TSharedPtr<FJsonObject> Root;
	if (!PuffersWater::LoadDataFile(TEXT("BathymetryGolden.json"), Json) ||
		!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) || !Root.IsValid())
	{
		AddError(TEXT("BathymetryGolden.json missing; run Scripts/water/make_bathymetry.py"));
		return false;
	}
	int32 Checked = 0;
	for (const TSharedPtr<FJsonValue>& V : Root->GetArrayField(TEXT("samples")))
	{
		const TSharedPtr<FJsonObject> S = V->AsObject();
		const FPuffersWaterBody* Body = Catalog.Find(FName(*S->GetStringField(TEXT("body"))));
		if (!Body)
		{
			AddError(FString::Printf(TEXT("golden body %s not in WaterBodies.json"), *S->GetStringField(TEXT("body"))));
			continue;
		}
		const FVector2D P(S->GetNumberField(TEXT("x")), S->GetNumberField(TEXT("y")));
		double Depth = 0.0;
		const bool bIn = FPuffersBathymetryRules::FloorDepth(*Body, P, Depth);
		double Expected = 0.0;
		const bool bExpectIn = S->TryGetNumberField(TEXT("depthM"), Expected);
		TestEqual(FString::Printf(TEXT("%s (%.0f, %.0f) in body"), *Body->Id.ToString(), P.X, P.Y), bIn, bExpectIn);
		if (bIn && bExpectIn)
		{
			TestEqual(FString::Printf(TEXT("%s (%.0f, %.0f) depth"), *Body->Id.ToString(), P.X, P.Y), Depth, Expected, 0.01);
		}
		++Checked;
	}
	TestTrue(TEXT("checked samples"), Checked > 50);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPuffersWaterBathymetryTest, "Puffers.Water.Bathymetry",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPuffersWaterBathymetryTest::RunTest(const FString&)
{
	using namespace PuffersWaterTests;
	FPuffersDepthProfile P;
	P.ShelfWidthM = 50; P.ShelfDepthM = 5; P.DropWidthM = 100; P.MaxDepthM = 30; P.MinDepthM = 0;

	TestEqual(TEXT("dry at the shore"), FPuffersBathymetryRules::ProfileDepth(P, 0.0), 0.0);
	double Last = 0.0;
	for (double D = 1.0; D < 300.0; D += 7.0)
	{
		const double Depth = FPuffersBathymetryRules::ProfileDepth(P, D);
		TestTrue(TEXT("gets deeper going out"), Depth >= Last - 1e-9);
		Last = Depth;
	}
	TestEqual(TEXT("shelf depth"), FPuffersBathymetryRules::ProfileDepth(P, 50.0), 5.0, 1e-6);
	TestEqual(TEXT("max depth"), FPuffersBathymetryRules::ProfileDepth(P, 500.0), 30.0, 1e-6);

	// A 1 km square lake: deepest in the middle, shallow at the edge, nothing outside.
	FPuffersWaterBody Lake = Square(1000.0, P);
	double Center = 0.0, Edge = 0.0, Out = 0.0;
	TestTrue(TEXT("center in"), FPuffersBathymetryRules::FloorDepth(Lake, FVector2D(500, 500), Center));
	TestTrue(TEXT("edge in"), FPuffersBathymetryRules::FloorDepth(Lake, FVector2D(500, 2), Edge));
	TestFalse(TEXT("outside"), FPuffersBathymetryRules::FloorDepth(Lake, FVector2D(1500, 500), Out));
	TestEqual(TEXT("center at max"), Center, 30.0, 1e-6);
	TestTrue(TEXT("edge shallow"), Edge < 1.0);

	// An island (hole) is dry.
	Lake.Rings.Add({ FVector2D(400, 400), FVector2D(600, 400), FVector2D(600, 600), FVector2D(400, 600) });
	TestFalse(TEXT("island is dry"), FPuffersBathymetryRules::FloorDepth(Lake, FVector2D(500, 500), Out));
	Lake.Rings.Pop();

	// A cutout (an island with its own landscape) is dry, but its shore doesn't make the floor shallow nearby.
	double Before = 0.0, After = 0.0, ShoreM = 0.0;
	FPuffersBathymetryRules::FloorDepth(Lake, FVector2D(500, 380), Before);
	Lake.Cutouts.Add({ FVector2D(400, 400), FVector2D(600, 400), FVector2D(600, 600), FVector2D(400, 600) });
	TestFalse(TEXT("cutout is dry"), FPuffersBathymetryRules::FloorDepth(Lake, FVector2D(500, 500), Out));
	TestTrue(TEXT("next to a cutout is water"), FPuffersBathymetryRules::FloorDepth(Lake, FVector2D(500, 380), After, &ShoreM));
	TestEqual(TEXT("cutout keeps the depth"), After, Before, 1e-9);
	TestEqual(TEXT("cutout counts as shore for sea life"), ShoreM, 20.0, 1e-6);
	Lake.Cutouts.Reset();

	// Features: a reef makes it shallower, a trench deeper, a cap limits depth.
	FPuffersWaterBody Sea = Square(2000.0, P);
	FPuffersSeabedFeature Reef;
	Reef.Type = EPuffersSeabedFeatureType::Reef; Reef.A = Reef.B = FVector2D(1000, 1000); Reef.RadiusM = 200; Reef.DepthDeltaM = -20;
	Sea.Features = { Reef };
	double WithReef = 0.0;
	FPuffersBathymetryRules::FloorDepth(Sea, FVector2D(1000, 1000), WithReef);
	TestEqual(TEXT("reef rises 20 m"), WithReef, 10.0, 1e-6);

	FPuffersSeabedFeature Cap;
	Cap.Type = EPuffersSeabedFeatureType::Cap; Cap.A = Cap.B = FVector2D(1000, 1000); Cap.RadiusM = 300; Cap.CapDepthM = 12;
	Sea.Features = { Cap };
	double Capped = 0.0;
	FPuffersBathymetryRules::FloorDepth(Sea, FVector2D(1000, 1000), Capped);
	TestEqual(TEXT("cap"), Capped, 12.0, 1e-6);

	// River: deepest on the centerline, dry past its banks, surface follows the path.
	FPuffersWaterBody River;
	River.Kind = EPuffersWaterKind::River;
	River.Profile = P;
	River.Profile.MinDepthM = 0.0;
	FPuffersRiverPoint A, B;
	A.P = FVector2D(0, 0); A.WidthM = 100; A.SurfaceZCm = 1000; A.ChannelDepthM = 4;
	B.P = FVector2D(0, 1000); B.WidthM = 100; B.SurfaceZCm = 0; B.ChannelDepthM = 4;
	River.Path = { A, B };
	River.ComputeBounds();
	double Mid = 0.0, Bank = 0.0;
	TestTrue(TEXT("river center"), FPuffersBathymetryRules::FloorDepth(River, FVector2D(0, 500), Mid));
	TestTrue(TEXT("river near bank"), FPuffersBathymetryRules::FloorDepth(River, FVector2D(45, 500), Bank));
	TestFalse(TEXT("past the bank"), FPuffersBathymetryRules::FloorDepth(River, FVector2D(60, 500), Out));
	TestEqual(TEXT("channel depth"), Mid, 4.0, 1e-6);
	TestTrue(TEXT("shallower at the bank"), Bank < Mid);
	TestEqual(TEXT("surface slopes"), FPuffersBathymetryRules::SurfaceZ(River, FVector2D(0, 500)), 500.0, 1e-6);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPuffersWaterSpeciesTest, "Puffers.Water.SpeciesPick",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPuffersWaterSpeciesTest::RunTest(const FString&)
{
	using namespace PuffersWaterTests;
	TArray<FPuffersSeaSpecies> All;
	All.Add(Species(TEXT("Shark"), EPuffersWaterType::Salt, EPuffersWaterKind::Ocean, 10, 200));
	All.Last().Behavior = EPuffersSeaLifeBehavior::Giant;
	All.Last().LengthM = 2.4;
	All.Last().MinShoreM = 300;
	All.Add(Species(TEXT("Koi"), EPuffersWaterType::Fresh, EPuffersWaterKind::Pond, 0.2, 4));
	All.Add(Species(TEXT("Clown"), EPuffersWaterType::Salt, EPuffersWaterKind::Ocean, 0.5, 15));
	All.Last().Biomes = { TEXT("Reef") };
	All.Add(Species(TEXT("Duck"), EPuffersWaterType::Fresh, EPuffersWaterKind::Pond, 0, 30));
	All.Last().Behavior = EPuffersSeaLifeBehavior::Surface;

	FPuffersSeaLifeContext Pond;
	Pond.WaterType = EPuffersWaterType::Fresh; Pond.Kind = EPuffersWaterKind::Pond; Pond.DepthM = 1; Pond.WaterDepthM = 2; Pond.ShoreM = 10;
	for (double Roll = 0.0; Roll < 1.0; Roll += 0.05)
	{
		const int32 I = FPuffersSeaLifeRules::Pick(All, Pond, Roll);
		TestTrue(TEXT("a pond only gets koi or ducks"), I == 1 || I == 3);
	}

	FPuffersSeaLifeContext Shore;
	Shore.WaterType = EPuffersWaterType::Salt; Shore.Kind = EPuffersWaterKind::Ocean; Shore.DepthM = 20; Shore.WaterDepthM = 30; Shore.ShoreM = 50;
	TestFalse(TEXT("no sharks by the beach"), FPuffersSeaLifeRules::CanLiveHere(All[0], Shore));
	Shore.ShoreM = 1000;
	TestTrue(TEXT("sharks offshore"), FPuffersSeaLifeRules::CanLiveHere(All[0], Shore));
	Shore.Kind = EPuffersWaterKind::Bay;
	TestTrue(TEXT("the bay counts as ocean"), FPuffersSeaLifeRules::CanLiveHere(All[0], Shore));

	FPuffersSeaLifeContext Reef = Shore;
	Reef.DepthM = 5; Reef.Biome = TEXT("Seagrass");
	TestFalse(TEXT("clownfish need a reef"), FPuffersSeaLifeRules::CanLiveHere(All[2], Reef));
	Reef.Biome = TEXT("Reef");
	TestTrue(TEXT("clownfish on the reef"), FPuffersSeaLifeRules::CanLiveHere(All[2], Reef));

	FPuffersSeaSpecies NoModel = All[1];
	NoModel.Mesh.Reset();
	TestFalse(TEXT("needs a model unless placeholders"), FPuffersSeaLifeRules::CanLiveHere(NoModel, Pond));
	Pond.bRequireAsset = false;
	TestTrue(TEXT("placeholders allowed"), FPuffersSeaLifeRules::CanLiveHere(NoModel, Pond));

	FPuffersSeaLifeConfig Cfg;
	TestEqual(TEXT("budget low"), FPuffersSeaLifeRules::BudgetFor(Cfg, 0), 60);
	TestEqual(TEXT("budget clamps"), FPuffersSeaLifeRules::BudgetFor(Cfg, 9), 1000);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPuffersWaterBoidTest, "Puffers.Water.Schooling",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPuffersWaterBoidTest::RunTest(const FString&)
{
	FPuffersBoidParams P;
	TArray<FPuffersBoid> Fish;
	FRandomStream R(7);
	for (int32 i = 0; i < 30; ++i)
	{
		FPuffersBoid B;
		B.Position = FVector(R.FRandRange(-50, 50), R.FRandRange(-50, 50), R.FRandRange(-300, -200));
		B.Velocity = FVector(100, 0, 0);
		Fish.Add(B);
	}
	const double Surface = 0.0, Floor = -500.0;
	for (int32 Step = 0; Step < 600; ++Step)
	{
		FPuffersBoidRules::Step(Fish, P, FVector(3000, 0, -250), Surface, Floor, FVector::ZeroVector, false, 1.f / 30.f);
	}
	double MinSep = 1e9;
	for (int32 i = 0; i < Fish.Num(); ++i)
	{
		TestTrue(TEXT("stays under the surface"), Fish[i].Position.Z < Surface);
		TestTrue(TEXT("stays over the floor"), Fish[i].Position.Z > Floor);
		const double Speed = Fish[i].Velocity.Size();
		TestTrue(TEXT("speed in range"), Speed <= P.MaxSpeed + 1.0 && Speed >= P.MinSpeed - 1.0);
		for (int32 j = i + 1; j < Fish.Num(); ++j)
		{
			MinSep = FMath::Min(MinSep, FVector::Dist(Fish[i].Position, Fish[j].Position));
		}
	}
	TestTrue(TEXT("fish don't pile into one spot"), MinSep > 1.0);

	// They flee a diver.
	TArray<FPuffersBoid> One = { FPuffersBoid() };
	One[0].Position = FVector(100, 0, -250);
	One[0].Velocity = FVector(-60, 0, 0);
	P.Behavior = EPuffersSeaLifeBehavior::Solo;
	for (int32 Step = 0; Step < 30; ++Step)
	{
		FPuffersBoidRules::Step(One, P, FVector(-3000, 0, -250), Surface, Floor, FVector(0, 0, -250), true, 1.f / 30.f);
	}
	TestTrue(TEXT("flees the player"), One[0].Position.X > 100.0);

	// Ducks ride the surface.
	TArray<FPuffersBoid> Duck = { FPuffersBoid() };
	Duck[0].Position = FVector(0, 0, -100);
	P.Behavior = EPuffersSeaLifeBehavior::Surface;
	for (int32 Step = 0; Step < 60; ++Step)
	{
		FPuffersBoidRules::Step(Duck, P, FVector(1000, 0, 0), Surface, Floor, FVector::ZeroVector, false, 1.f / 30.f);
	}
	TestEqual(TEXT("duck on the surface"), Duck[0].Position.Z, Surface, 15.0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPuffersWaterSwimTest, "Puffers.Water.Swimming",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPuffersWaterSwimTest::RunTest(const FString&)
{
	TestEqual(TEXT("dry"), FPuffersSwimRules::Immersion(0.0, 200.0, 90.0), 0.f);
	TestEqual(TEXT("waist deep"), FPuffersSwimRules::Immersion(0.0, 0.0, 90.0), 0.5f, 1e-4f);
	TestEqual(TEXT("under"), FPuffersSwimRules::Immersion(0.0, -500.0, 90.0), 1.f);

	FPuffersSwimConfig C;
	C.BreathSeconds = 10.f; C.BreathRecoverPerSecond = 5.f; C.DrownDamagePerSecond = 10.f; C.FastSwimBreathRate = 2.f;
	float Breath = 10.f;
	float Damage = 0.f;
	for (int32 i = 0; i < 9; ++i)
	{
		Damage += FPuffersSwimRules::StepBreath(C, Breath, true, false, 2.0, 1.f);
	}
	TestEqual(TEXT("air left after 9 s"), Breath, 1.f, 1e-4f);
	TestEqual(TEXT("no damage yet"), Damage, 0.f);
	Damage = FPuffersSwimRules::StepBreath(C, Breath, true, false, 2.0, 2.f);
	TestEqual(TEXT("drowning damage for the 1 s without air"), Damage, 10.f, 1e-3f);
	FPuffersSwimRules::StepBreath(C, Breath, false, false, 0.0, 1.f);
	TestEqual(TEXT("breath comes back at the surface"), Breath, 5.f, 1e-4f);
	TestTrue(TEXT("fast swimming uses more air"), FPuffersSwimRules::BreathRate(C, true, 2.0) > FPuffersSwimRules::BreathRate(C, false, 2.0));
	TestTrue(TEXT("deep water uses more air"), FPuffersSwimRules::BreathRate(C, false, 90.0) > FPuffersSwimRules::BreathRate(C, false, 5.0));
	TestTrue(TEXT("darker deeper"), FPuffersSwimRules::Darkness(C, 60.0, 20.0) > FPuffersSwimRules::Darkness(C, 5.0, 20.0));
	TestTrue(TEXT("murky water is darker"), FPuffersSwimRules::Darkness(C, 10.0, 4.0) > FPuffersSwimRules::Darkness(C, 10.0, 35.0));
	return true;
}

#endif
