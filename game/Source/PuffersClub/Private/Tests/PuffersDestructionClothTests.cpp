#include "Misc/AutomationTest.h"
#include "Destruction/PuffersDestructionTypes.h"
#include "Cloth/PuffersClothComponent.h"

#if WITH_DEV_AUTOMATION_TESTS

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
