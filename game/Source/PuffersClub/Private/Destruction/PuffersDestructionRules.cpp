#include "Destruction/PuffersDestructionTypes.h"

float PuffersDestruction::StrainForDamage(const FPuffersDestructionProfile& Profile, float Damage)
{
	if (Damage <= 0.f || Damage < Profile.MinDamage)
	{
		return 0.f;
	}
	return Damage * Profile.StrainPerDamage;
}

float PuffersDestruction::DamageFromImpulse(const FPuffersDestructionConfig& Config, float ImpulseKgCmPerS)
{
	// kg*cm/s -> N*s (kg*m/s) -> kN*s
	const float KNs = ImpulseKgCmPerS / 100.f / 1000.f;
	return KNs < Config.VehicleMinImpactKNs ? 0.f : (KNs - Config.VehicleMinImpactKNs) * Config.VehicleImpactDamagePerKNs * 10.f;
}

FPuffersDestructionTier PuffersDestruction::TierFor(const FPuffersDestructionConfig& Config, FName Tier)
{
	if (const FPuffersDestructionTier* T = Config.Tiers.FindByPredicate([Tier](const FPuffersDestructionTier& E) { return E.Tier == Tier; }))
	{
		return *T;
	}
	if (const FPuffersDestructionTier* M = Config.Tiers.FindByPredicate([](const FPuffersDestructionTier& E) { return E.Tier == TEXT("Medium"); }))
	{
		return *M;
	}
	return FPuffersDestructionTier();
}
