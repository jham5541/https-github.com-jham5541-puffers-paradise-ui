// Render tiers, wind and lighting zone presets. Filter "Puffers.Render".

#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Rendering/PuffersRenderTierRules.h"
#include "World/PuffersLightingZone.h"
#include "World/PuffersWindTypes.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace PuffersRenderTests
{
	FPuffersHardwareInfo Gpu(int32 Vendor, int32 RamGB, int32 VramGB, bool bRT, bool bSM6 = true)
	{
		FPuffersHardwareInfo I;
		I.GpuVendorId = Vendor;
		I.RamGB = RamGB;
		I.VramGB = VramGB;
		I.bSupportsHardwareRayTracing = bRT;
		I.bSupportsSM6 = bSM6;
		return I;
	}

	FString ProjectJson(const TCHAR* Relative)
	{
		FString Json;
		FFileHelper::LoadFileToString(Json, *(FPaths::ProjectContentDir() / Relative));
		return Json;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPuffersRenderTierPickTest, "Puffers.Render.TierPick",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPuffersRenderTierPickTest::RunTest(const FString&)
{
	using namespace PuffersRenderTests;
	const FPuffersRenderTierThresholds T;
	TestEqual(TEXT("Intel Iris Mac is Low"), FPuffersRenderTierRules::Pick(Gpu(FPuffersHardwareInfo::VendorIntel, 8, 1, false), T), EPuffersRenderTier::Low);
	TestEqual(TEXT("8 GB RAM is Low even on NVIDIA"), FPuffersRenderTierRules::Pick(Gpu(FPuffersHardwareInfo::VendorNvidia, 8, 8, true), T), EPuffersRenderTier::Low);
	TestEqual(TEXT("No SM6 is Low"), FPuffersRenderTierRules::Pick(Gpu(FPuffersHardwareInfo::VendorNvidia, 32, 8, true, false), T), EPuffersRenderTier::Low);
	TestEqual(TEXT("M3 is Medium"), FPuffersRenderTierRules::Pick(Gpu(FPuffersHardwareInfo::VendorApple, 16, 16, false), T), EPuffersRenderTier::Medium);
	TestEqual(TEXT("GTX without RT is Medium"), FPuffersRenderTierRules::Pick(Gpu(FPuffersHardwareInfo::VendorNvidia, 16, 6, false), T), EPuffersRenderTier::Medium);
	TestEqual(TEXT("RTX 3060 Ti 8 GB is High"), FPuffersRenderTierRules::Pick(Gpu(FPuffersHardwareInfo::VendorNvidia, 16, 8, true), T), EPuffersRenderTier::High);
	TestEqual(TEXT("RTX 3050 6 GB is Medium"), FPuffersRenderTierRules::Pick(Gpu(FPuffersHardwareInfo::VendorNvidia, 16, 6, true), T), EPuffersRenderTier::Medium);
	TestEqual(TEXT("RTX 4080 + 32 GB is Ultra"), FPuffersRenderTierRules::Pick(Gpu(FPuffersHardwareInfo::VendorNvidia, 32, 16, true), T), EPuffersRenderTier::Ultra);
	TestEqual(TEXT("16 GB VRAM but 16 GB RAM is High"), FPuffersRenderTierRules::Pick(Gpu(FPuffersHardwareInfo::VendorNvidia, 16, 16, true), T), EPuffersRenderTier::High);

	TestFalse(TEXT("auto clears override"), FPuffersRenderTierRules::ParseOverride(TEXT("auto")).IsSet());
	TestEqual(TEXT("'ultra' parses"), FPuffersRenderTierRules::ParseOverride(TEXT(" Ultra ")).Get(EPuffersRenderTier::Low), EPuffersRenderTier::Ultra);
	TestEqual(TEXT("'9' clamps to Ultra"), FPuffersRenderTierRules::ParseOverride(TEXT("9")).Get(EPuffersRenderTier::Low), EPuffersRenderTier::Ultra);
	TestFalse(TEXT("junk is ignored"), FPuffersRenderTierRules::ParseOverride(TEXT("potato")).IsSet());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPuffersRenderTierCatalogTest, "Puffers.Render.TierCatalog",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPuffersRenderTierCatalogTest::RunTest(const FString&)
{
	FPuffersRenderTierCatalog Catalog;
	FString Error;
	TestFalse(TEXT("empty JSON fails"), Catalog.LoadFromString(TEXT("{}"), Error));
	TestEqual(TEXT("missing tiers fall back to the safe Low tier"), Catalog.Get(EPuffersRenderTier::High).Tier, EPuffersRenderTier::Low);

	const FString Json = TEXT(R"({"Tiers":[{"Tier":0,"Name":"L","CVars":{"r.A":"0"}},{"Tier":2,"Name":"H","Scalability":3,"DynamicWind":true,"CVars":{"r.A":"1"}}],"Rules":{"HighMinVramGB":6}})");
	TestTrue(TEXT("inline catalog loads"), Catalog.LoadFromString(Json, Error));
	TestEqual(TEXT("Medium falls back to Low"), Catalog.Get(EPuffersRenderTier::Medium).Name, FString(TEXT("L")));
	TestEqual(TEXT("Ultra falls back to High"), Catalog.Get(EPuffersRenderTier::Ultra).Name, FString(TEXT("H")));
	TestTrue(TEXT("High has Dynamic Wind"), Catalog.Get(EPuffersRenderTier::High).bDynamicWind);
	TestEqual(TEXT("CVar value read"), Catalog.Get(EPuffersRenderTier::High).CVars.FindRef(TEXT("r.A")), FString(TEXT("1")));
	TestEqual(TEXT("threshold override read"), Catalog.Thresholds.HighMinVramGB, 6);

	FPuffersRenderTierCatalog Project;
	if (TestTrue(TEXT("project RenderTiers.json loads"), Project.LoadFromString(PuffersRenderTests::ProjectJson(TEXT("Data/Rendering/RenderTiers.json")), Error)))
	{
		TestEqual(TEXT("four tiers"), Project.Tiers.Num(), 4);
		TestTrue(TEXT("Low tier uses ambient fill"), Project.Get(EPuffersRenderTier::Low).bAmbientFill);
		TestFalse(TEXT("Low tier has no Nanite foliage"), Project.Get(EPuffersRenderTier::Low).bNaniteFoliage);
		TestEqual(TEXT("Low tier turns Lumen off"), Project.Get(EPuffersRenderTier::Low).CVars.FindRef(TEXT("r.DynamicGlobalIlluminationMethod")), FString(TEXT("0")));
		TestEqual(TEXT("High tier uses hardware Lumen"), Project.Get(EPuffersRenderTier::High).CVars.FindRef(TEXT("r.Lumen.HardwareRayTracing")), FString(TEXT("1")));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPuffersWindRulesTest, "Puffers.Render.Wind",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPuffersWindRulesTest::RunTest(const FString&)
{
	FPuffersWindPreset Storm;
	Storm.Id = TEXT("Storm");
	Storm.BaseSpeed = 18.f;
	Storm.GustStrength = 0.9f;
	Storm.GustPeriod = 4.f;
	Storm.DirectionWander = 30.f;

	const FPuffersWindState A = FPuffersWindRules::Sample(Storm, 90.f, 12.5, 7);
	const FPuffersWindState B = FPuffersWindRules::Sample(Storm, 90.f, 12.5, 7);
	TestEqual(TEXT("deterministic speed"), A.Speed, B.Speed);
	TestTrue(TEXT("direction is a unit XY vector"), FMath::IsNearlyEqual(A.Direction.Size(), 1.f, 1e-4f) && A.Direction.Z == 0.f);

	float MinSpeed = TNumericLimits<float>::Max();
	float MaxSpeed = 0.f;
	for (int32 i = 0; i < 2000; ++i)
	{
		const FPuffersWindState S = FPuffersWindRules::Sample(Storm, 90.f, i * 0.05, 7);
		TestTrue(TEXT("gust within 0-1"), S.Gust >= 0.f && S.Gust <= 1.f);
		MinSpeed = FMath::Min(MinSpeed, S.Speed);
		MaxSpeed = FMath::Max(MaxSpeed, S.Speed);
		const float Yaw = FMath::RadiansToDegrees(FMath::Atan2(S.Direction.Y, S.Direction.X));
		TestTrue(TEXT("direction stays within wander"), FMath::Abs(FMath::FindDeltaAngleDegrees(90.f, Yaw)) <= Storm.DirectionWander + 0.01f);
	}
	TestTrue(TEXT("speed never drops below base"), MinSpeed >= Storm.BaseSpeed - 0.001f);
	TestTrue(TEXT("speed never exceeds base * (1 + gust strength)"), MaxSpeed <= Storm.BaseSpeed * 1.9f + 0.001f);
	TestTrue(TEXT("gusts actually happen"), MaxSpeed > Storm.BaseSpeed * 1.4f);

	FPuffersWindPreset Calm;
	Calm.Id = TEXT("Calm");
	Calm.BaseSpeed = 1.f;
	const FPuffersWindPreset Half = FPuffersWindRules::Blend(Calm, Storm, 0.5f);
	TestEqual(TEXT("blend halfway"), Half.BaseSpeed, 9.5f);
	TestEqual(TEXT("blend id switches at half"), Half.Id, FName(TEXT("Storm")));
	TestEqual(TEXT("labels"), FPuffersWindRules::Describe(20.f), FString(TEXT("Gale")));

	FPuffersWindConfig Config;
	FString Error;
	if (TestTrue(TEXT("project Wind.json loads"), Config.LoadFromString(PuffersRenderTests::ProjectJson(TEXT("Data/World/Wind.json")), Error)))
	{
		TestNotNull(TEXT("has Storm"), Config.Find(TEXT("Storm")));
		TestNotNull(TEXT("default preset exists"), Config.Find(Config.DefaultPreset));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPuffersLightingPresetTest, "Puffers.Render.LightingZones",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPuffersLightingPresetTest::RunTest(const FString&)
{
	FPuffersLightingCatalog Catalog;
	FString Error;
	if (!TestTrue(TEXT("project LightingZones.json loads"), Catalog.LoadFromString(PuffersRenderTests::ProjectJson(TEXT("Data/World/LightingZones.json")), Error)))
	{
		return false;
	}
	TestNotNull(TEXT("has Apartment"), Catalog.Find(TEXT("Apartment")));
	TestEqual(TEXT("Deko apartment -> Apartment"), Catalog.MatchByName(TEXT("Deko_MatrixDemo_Apartment")), FName(TEXT("Apartment")));
	TestEqual(TEXT("Pink Haze -> Club"), Catalog.MatchByName(TEXT("L_PinkHaze_Interior")), FName(TEXT("Club")));
	TestEqual(TEXT("Penitentiary -> Prison"), Catalog.MatchByName(TEXT("L_PuffingtonPenitentiary")), FName(TEXT("Prison")));
	TestEqual(TEXT("Cigar room -> Lounge"), Catalog.MatchByName(TEXT("Cigar_room")), FName(TEXT("Lounge")));
	TestEqual(TEXT("unknown -> None"), Catalog.MatchByName(TEXT("SM_Rock_01")), NAME_None);

	FPostProcessSettings Settings;
	APuffersLightingZone::ApplyToSettings(*Catalog.Find(TEXT("Apartment")), Settings);
	TestTrue(TEXT("skylight leaking overridden"), Settings.bOverride_LumenSkylightLeaking == 1);
	TestTrue(TEXT("exposure overridden"), Settings.bOverride_AutoExposureBias == 1);
	return true;
}

#endif
