#include "Water/PuffersWaterTypes.h"
#include "Dom/JsonObject.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

DEFINE_LOG_CATEGORY_STATIC(LogPuffersWaterData, Log, All);

namespace
{
	TSharedPtr<FJsonObject> ParseObject(const FString& Json, FString& OutError)
	{
		TSharedPtr<FJsonObject> Root;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
		if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
		{
			OutError = FString::Printf(TEXT("invalid JSON: %s"), *Reader->GetErrorMessage());
			return nullptr;
		}
		return Root;
	}

	double Num(const TSharedPtr<FJsonObject>& O, const TCHAR* Key, double Default)
	{
		double V = Default;
		return O.IsValid() && O->TryGetNumberField(Key, V) ? V : Default;
	}

	FString Str(const TSharedPtr<FJsonObject>& O, const TCHAR* Key, const FString& Default = FString())
	{
		FString V;
		return O.IsValid() && O->TryGetStringField(Key, V) ? V : Default;
	}

	bool Bool(const TSharedPtr<FJsonObject>& O, const TCHAR* Key, bool Default)
	{
		bool V = Default;
		return O.IsValid() && O->TryGetBoolField(Key, V) ? V : Default;
	}

	TArray<double> Nums(const TSharedPtr<FJsonObject>& O, const TCHAR* Key)
	{
		TArray<double> Out;
		const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
		if (O.IsValid() && O->TryGetArrayField(Key, Arr))
		{
			for (const TSharedPtr<FJsonValue>& V : *Arr)
			{
				double D = 0.0;
				if (V.IsValid() && V->TryGetNumber(D))
				{
					Out.Add(D);
				}
			}
		}
		return Out;
	}

	TArray<FString> Strs(const TSharedPtr<FJsonObject>& O, const TCHAR* Key)
	{
		TArray<FString> Out;
		const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
		if (O.IsValid() && O->TryGetArrayField(Key, Arr))
		{
			for (const TSharedPtr<FJsonValue>& V : *Arr)
			{
				FString S;
				if (V.IsValid() && V->TryGetString(S))
				{
					Out.Add(S);
				}
			}
		}
		return Out;
	}

	FVector2D Vec2(const TSharedPtr<FJsonObject>& O, const TCHAR* Key, const FVector2D& Default)
	{
		const TArray<double> N = Nums(O, Key);
		return N.Num() >= 2 ? FVector2D(N[0], N[1]) : Default;
	}

	FSoftObjectPath AssetPath(const TSharedPtr<FJsonObject>& O, const TCHAR* Key)
	{
		FString S = Str(O, Key);
		S.TrimStartAndEndInline();
		if (S.IsEmpty())
		{
			return FSoftObjectPath();
		}
		// Accept "/Game/Foo/SM_Bar" as well as "/Game/Foo/SM_Bar.SM_Bar".
		if (!S.Contains(TEXT(".")))
		{
			S = S + TEXT(".") + FPaths::GetBaseFilename(S);
		}
		return FSoftObjectPath(S);
	}

	FPuffersDepthProfile ParseProfile(const TSharedPtr<FJsonObject>& O)
	{
		FPuffersDepthProfile P;
		P.ShelfWidthM = FMath::Max(0.01, Num(O, TEXT("shelfWidthM"), P.ShelfWidthM));
		P.ShelfDepthM = Num(O, TEXT("shelfDepthM"), P.ShelfDepthM);
		P.DropWidthM = FMath::Max(0.0, Num(O, TEXT("dropWidthM"), P.DropWidthM));
		P.MaxDepthM = Num(O, TEXT("maxDepthM"), P.MaxDepthM);
		P.NoiseAmpM = Num(O, TEXT("noiseAmpM"), P.NoiseAmpM);
		P.NoiseScaleM = Num(O, TEXT("noiseScaleM"), P.NoiseScaleM);
		P.MinDepthM = Num(O, TEXT("minDepthM"), P.MinDepthM);
		return P;
	}

	FLinearColor Color(const TSharedPtr<FJsonObject>& O, const TCHAR* Key, const FLinearColor& Default)
	{
		const TArray<double> N = Nums(O, Key);
		return N.Num() >= 3 ? FLinearColor(N[0], N[1], N[2], 1.f) : Default;
	}

	template <typename EnumT>
	TArray<EnumT> ParseList(const TArray<FString>& In, bool (*Parse)(const FString&, EnumT&))
	{
		TArray<EnumT> Out;
		for (const FString& S : In)
		{
			EnumT E;
			if (Parse(S, E))
			{
				Out.AddUnique(E);
			}
		}
		return Out;
	}
}

namespace PuffersWater
{
	bool ParseKind(const FString& S, EPuffersWaterKind& Out)
	{
		static const TPair<const TCHAR*, EPuffersWaterKind> Map[] = {
			{ TEXT("Ocean"), EPuffersWaterKind::Ocean }, { TEXT("Bay"), EPuffersWaterKind::Bay }, { TEXT("Lake"), EPuffersWaterKind::Lake },
			{ TEXT("Pond"), EPuffersWaterKind::Pond }, { TEXT("River"), EPuffersWaterKind::River }, { TEXT("Pool"), EPuffersWaterKind::Pool } };
		for (const auto& P : Map) { if (S.Equals(P.Key, ESearchCase::IgnoreCase)) { Out = P.Value; return true; } }
		return false;
	}

	bool ParseType(const FString& S, EPuffersWaterType& Out)
	{
		static const TPair<const TCHAR*, EPuffersWaterType> Map[] = {
			{ TEXT("Salt"), EPuffersWaterType::Salt }, { TEXT("Fresh"), EPuffersWaterType::Fresh },
			{ TEXT("Brackish"), EPuffersWaterType::Brackish }, { TEXT("Chlorinated"), EPuffersWaterType::Chlorinated } };
		for (const auto& P : Map) { if (S.Equals(P.Key, ESearchCase::IgnoreCase)) { Out = P.Value; return true; } }
		return false;
	}

	bool ParseFeature(const FString& S, EPuffersSeabedFeatureType& Out)
	{
		static const TPair<const TCHAR*, EPuffersSeabedFeatureType> Map[] = {
			{ TEXT("Reef"), EPuffersSeabedFeatureType::Reef }, { TEXT("Kelp"), EPuffersSeabedFeatureType::Kelp },
			{ TEXT("Wreck"), EPuffersSeabedFeatureType::Wreck }, { TEXT("Trench"), EPuffersSeabedFeatureType::Trench },
			{ TEXT("Seamount"), EPuffersSeabedFeatureType::Seamount }, { TEXT("Cap"), EPuffersSeabedFeatureType::Cap },
			{ TEXT("Stash"), EPuffersSeabedFeatureType::Stash } };
		for (const auto& P : Map) { if (S.Equals(P.Key, ESearchCase::IgnoreCase)) { Out = P.Value; return true; } }
		return false;
	}

	bool ParseBehavior(const FString& S, EPuffersSeaLifeBehavior& Out)
	{
		static const TPair<const TCHAR*, EPuffersSeaLifeBehavior> Map[] = {
			{ TEXT("School"), EPuffersSeaLifeBehavior::School }, { TEXT("Solo"), EPuffersSeaLifeBehavior::Solo },
			{ TEXT("Bottom"), EPuffersSeaLifeBehavior::Bottom }, { TEXT("Drifter"), EPuffersSeaLifeBehavior::Drifter },
			{ TEXT("Surface"), EPuffersSeaLifeBehavior::Surface }, { TEXT("Giant"), EPuffersSeaLifeBehavior::Giant } };
		for (const auto& P : Map) { if (S.Equals(P.Key, ESearchCase::IgnoreCase)) { Out = P.Value; return true; } }
		return false;
	}

	FString KindName(EPuffersWaterKind Kind)
	{
		switch (Kind)
		{
		case EPuffersWaterKind::Ocean: return TEXT("Ocean");
		case EPuffersWaterKind::Bay: return TEXT("Bay");
		case EPuffersWaterKind::Lake: return TEXT("Lake");
		case EPuffersWaterKind::Pond: return TEXT("Pond");
		case EPuffersWaterKind::River: return TEXT("River");
		default: return TEXT("Pool");
		}
	}

	FString TypeName(EPuffersWaterType Type)
	{
		switch (Type)
		{
		case EPuffersWaterType::Salt: return TEXT("Salt");
		case EPuffersWaterType::Fresh: return TEXT("Fresh");
		case EPuffersWaterType::Brackish: return TEXT("Brackish");
		default: return TEXT("Chlorinated");
		}
	}

	bool LoadDataFile(const TCHAR* File, FString& OutJson)
	{
		const FString Path = FPaths::ProjectContentDir() / TEXT("Data/Water") / File;
		if (!FFileHelper::LoadFileToString(OutJson, *Path))
		{
			UE_LOG(LogPuffersWaterData, Warning, TEXT("Missing %s"), *Path);
			return false;
		}
		return true;
	}
}

void FPuffersWaterBody::ComputeBounds()
{
	Bounds = FBox2D(ForceInit);
	if (IsRiver())
	{
		double Pad = 0.0;
		for (const FPuffersRiverPoint& P : Path)
		{
			Bounds += P.P;
			Pad = FMath::Max(Pad, P.WidthM * 0.5);
		}
		Bounds = Bounds.ExpandBy(Pad);
	}
	else if (Rings.Num() > 0)
	{
		for (const FVector2D& P : Rings[0])
		{
			Bounds += P;
		}
	}
}

bool FPuffersWaterCatalog::LoadFromString(const FString& Json, FString& OutError)
{
	const TSharedPtr<FJsonObject> Root = ParseObject(Json, OutError);
	if (!Root)
	{
		return false;
	}

	Bodies.Reset();
	Profiles.Reset();

	const TSharedPtr<FJsonObject>* MapObj = nullptr;
	if (Root->TryGetObjectField(TEXT("mapToWorld"), MapObj))
	{
		WorldOriginOnMapM = Vec2(*MapObj, TEXT("worldOriginOnMapM"), WorldOriginOnMapM);
		CmPerM = Num(*MapObj, TEXT("cmPerM"), CmPerM);
	}

	const TSharedPtr<FJsonObject>* ProfObj = nullptr;
	if (Root->TryGetObjectField(TEXT("profiles"), ProfObj))
	{
		for (const auto& Pair : (*ProfObj)->Values)
		{
			Profiles.Add(FName(*Pair.Key), ParseProfile(Pair.Value->AsObject()));
		}
	}

	const TArray<TSharedPtr<FJsonValue>>* BodyArr = nullptr;
	if (!Root->TryGetArrayField(TEXT("bodies"), BodyArr))
	{
		OutError = TEXT("no 'bodies' array");
		return false;
	}

	for (const TSharedPtr<FJsonValue>& V : *BodyArr)
	{
		const TSharedPtr<FJsonObject> O = V.IsValid() ? V->AsObject() : nullptr;
		if (!O)
		{
			continue;
		}
		FPuffersWaterBody B;
		B.Id = FName(*Str(O, TEXT("id")));
		B.Name = Str(O, TEXT("name"), B.Id.ToString());
		if (B.Id.IsNone() || !PuffersWater::ParseKind(Str(O, TEXT("kind")), B.Kind))
		{
			OutError = FString::Printf(TEXT("body '%s' needs an id and a known kind"), *B.Id.ToString());
			return false;
		}
		PuffersWater::ParseType(Str(O, TEXT("water"), TEXT("Fresh")), B.WaterType);
		B.SurfaceZCm = Num(O, TEXT("surfaceZCm"), 0.0);
		B.ProfileId = FName(*Str(O, TEXT("profile"), PuffersWater::KindName(B.Kind)));
		if (const FPuffersDepthProfile* P = Profiles.Find(B.ProfileId))
		{
			B.Profile = *P;
		}
		B.Seed = static_cast<int32>(Num(O, TEXT("seed"), 1.0));
		B.VisibilityM = Num(O, TEXT("visibilityM"), B.VisibilityM);
		B.FogColor = Color(O, TEXT("fogColor"), B.FogColor);

		auto ReadRings = [&O](const TCHAR* Field, TArray<TArray<FVector2D>>& Out)
		{
			const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
			if (!O->TryGetArrayField(Field, Arr))
			{
				return;
			}
			for (const TSharedPtr<FJsonValue>& RV : *Arr)
			{
				const TArray<TSharedPtr<FJsonValue>>* Flat = nullptr;
				if (!RV.IsValid() || !RV->TryGetArray(Flat))
				{
					continue;
				}
				TArray<FVector2D>& Ring = Out.AddDefaulted_GetRef();
				for (int32 i = 0; i + 1 < Flat->Num(); i += 2)
				{
					Ring.Add(FVector2D((*Flat)[i]->AsNumber(), (*Flat)[i + 1]->AsNumber()));
				}
			}
		};
		ReadRings(TEXT("rings"), B.Rings);
		ReadRings(TEXT("cutouts"), B.Cutouts);

		const TArray<double> PathNums = Nums(O, TEXT("path"));
		const int32 Stride = static_cast<int32>(Num(O, TEXT("pathStride"), 5.0));
		for (int32 i = 0; Stride >= 5 && i + 4 < PathNums.Num(); i += Stride)
		{
			FPuffersRiverPoint P;
			P.P = FVector2D(PathNums[i], PathNums[i + 1]);
			P.WidthM = PathNums[i + 2];
			P.SurfaceZCm = PathNums[i + 3];
			P.ChannelDepthM = PathNums[i + 4];
			B.Path.Add(P);
		}

		const TArray<TSharedPtr<FJsonValue>>* FeatArr = nullptr;
		if (O->TryGetArrayField(TEXT("features"), FeatArr))
		{
			for (const TSharedPtr<FJsonValue>& FV : *FeatArr)
			{
				const TSharedPtr<FJsonObject> F = FV.IsValid() ? FV->AsObject() : nullptr;
				FPuffersSeabedFeature Feat;
				if (!F || !PuffersWater::ParseFeature(Str(F, TEXT("type")), Feat.Type))
				{
					continue;
				}
				Feat.Id = FName(*Str(F, TEXT("id")));
				Feat.A = Vec2(F, TEXT("a"), FVector2D::ZeroVector);
				Feat.B = Vec2(F, TEXT("b"), Feat.A);
				Feat.RadiusM = Num(F, TEXT("radiusM"), 100.0);
				Feat.InnerM = Num(F, TEXT("innerM"), 0.0);
				Feat.DepthDeltaM = Num(F, TEXT("depthDeltaM"), 0.0);
				Feat.CapDepthM = Num(F, TEXT("capDepthM"), 0.0);
				Feat.Note = Str(F, TEXT("note"));
				B.Features.Add(Feat);
			}
		}

		if (B.IsRiver() ? B.Path.Num() < 2 : (B.Rings.Num() == 0 || B.Rings[0].Num() < 3))
		{
			OutError = FString::Printf(TEXT("body '%s' has no shape"), *B.Id.ToString());
			return false;
		}
		B.ComputeBounds();
		Bodies.Add(MoveTemp(B));
	}
	return true;
}

const FPuffersWaterBody* FPuffersWaterCatalog::Find(FName Id) const
{
	return Bodies.FindByPredicate([Id](const FPuffersWaterBody& B) { return B.Id == Id; });
}

bool FPuffersSeabedConfig::LoadFromString(const FString& Json, FString& OutError)
{
	const TSharedPtr<FJsonObject> Root = ParseObject(Json, OutError);
	if (!Root)
	{
		return false;
	}
	CellSizeM = FMath::Max(5.0, Num(Root, TEXT("cellSizeM"), CellSizeM));
	RadiusM = FMath::Max(CellSizeM, Num(Root, TEXT("radiusM"), RadiusM));
	MaxPerCell = static_cast<int32>(Num(Root, TEXT("maxPerCell"), MaxPerCell));

	FeatureBiomes.Reset();
	const TSharedPtr<FJsonObject>* FB = nullptr;
	if (Root->TryGetObjectField(TEXT("featureBiomes"), FB))
	{
		for (const auto& Pair : (*FB)->Values)
		{
			EPuffersSeabedFeatureType T;
			FString Biome;
			if (PuffersWater::ParseFeature(Pair.Key, T) && Pair.Value->TryGetString(Biome))
			{
				FeatureBiomes.Add(T, FName(*Biome));
			}
		}
	}

	Rules.Reset();
	const TArray<TSharedPtr<FJsonValue>>* RuleArr = nullptr;
	if (Root->TryGetArrayField(TEXT("rules"), RuleArr))
	{
		for (const TSharedPtr<FJsonValue>& RV : *RuleArr)
		{
			const TSharedPtr<FJsonObject> R = RV.IsValid() ? RV->AsObject() : nullptr;
			if (!R)
			{
				continue;
			}
			FPuffersSeabedRule Rule;
			Rule.Kinds = ParseList<EPuffersWaterKind>(Strs(R, TEXT("kinds")), &PuffersWater::ParseKind);
			Rule.MaxDepthM = Num(R, TEXT("maxDepthM"), 1e9);
			Rule.Biome = FName(*Str(R, TEXT("biome")));
			Rules.Add(Rule);
		}
	}

	Biomes.Reset();
	const TSharedPtr<FJsonObject>* BiomeObj = nullptr;
	if (Root->TryGetObjectField(TEXT("biomes"), BiomeObj))
	{
		for (const auto& Pair : (*BiomeObj)->Values)
		{
			TArray<FPuffersSeabedDressing>& List = Biomes.Add(FName(*Pair.Key));
			const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
			if (!Pair.Value->TryGetArray(Arr))
			{
				continue;
			}
			for (const TSharedPtr<FJsonValue>& DV : *Arr)
			{
				const TSharedPtr<FJsonObject> D = DV.IsValid() ? DV->AsObject() : nullptr;
				if (!D)
				{
					continue;
				}
				FPuffersSeabedDressing Item;
				Item.Id = FName(*Str(D, TEXT("id")));
				Item.Mesh = AssetPath(D, TEXT("mesh"));
				Item.PerCell = static_cast<int32>(Num(D, TEXT("perCell"), Item.PerCell));
				Item.Scale = Vec2(D, TEXT("scale"), Item.Scale);
				Item.SinkCm = Num(D, TEXT("sinkCm"), 0.0);
				Item.MinDepthM = Num(D, TEXT("minDepthM"), 0.0);
				Item.MaxDepthM = Num(D, TEXT("maxDepthM"), 100000.0);
				Item.bOnSurface = Bool(D, TEXT("onSurface"), false);
				List.Add(Item);
			}
		}
	}
	return true;
}

bool FPuffersSeaLifeConfig::LoadFromString(const FString& Json, FString& OutError)
{
	const TSharedPtr<FJsonObject> Root = ParseObject(Json, OutError);
	if (!Root)
	{
		return false;
	}

	const TSharedPtr<FJsonObject>* BudgetObj = nullptr;
	if (Root->TryGetObjectField(TEXT("budget"), BudgetObj))
	{
		Budget = {
			static_cast<int32>(Num(*BudgetObj, TEXT("Low"), 60)), static_cast<int32>(Num(*BudgetObj, TEXT("Medium"), 220)),
			static_cast<int32>(Num(*BudgetObj, TEXT("High"), 500)), static_cast<int32>(Num(*BudgetObj, TEXT("Ultra"), 1000)) };
	}
	SpawnRadiusM = Num(Root, TEXT("spawnRadiusM"), SpawnRadiusM);
	DespawnRadiusM = FMath::Max(SpawnRadiusM + 5.0, Num(Root, TEXT("despawnRadiusM"), DespawnRadiusM));
	MaxGroups = static_cast<int32>(Num(Root, TEXT("maxGroups"), MaxGroups));
	AboveWaterActiveM = Num(Root, TEXT("aboveWaterActiveM"), AboveWaterActiveM);
	FleeRadiusM = Num(Root, TEXT("fleeRadiusM"), FleeRadiusM);

	Species.Reset();
	const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
	if (!Root->TryGetArrayField(TEXT("species"), Arr))
	{
		OutError = TEXT("no 'species' array");
		return false;
	}
	for (const TSharedPtr<FJsonValue>& V : *Arr)
	{
		const TSharedPtr<FJsonObject> O = V.IsValid() ? V->AsObject() : nullptr;
		if (!O)
		{
			continue;
		}
		FPuffersSeaSpecies S;
		S.Id = FName(*Str(O, TEXT("id")));
		S.Name = Str(O, TEXT("name"), S.Id.ToString());
		S.Water = ParseList<EPuffersWaterType>(Strs(O, TEXT("water")), &PuffersWater::ParseType);
		S.Kinds = ParseList<EPuffersWaterKind>(Strs(O, TEXT("kinds")), &PuffersWater::ParseKind);
		for (const FString& B : Strs(O, TEXT("biomes")))
		{
			S.Biomes.Add(FName(*B));
		}
		S.DepthM = Vec2(O, TEXT("depthM"), S.DepthM);
		if (!PuffersWater::ParseBehavior(Str(O, TEXT("behavior"), TEXT("School")), S.Behavior))
		{
			OutError = FString::Printf(TEXT("species '%s' has an unknown behavior"), *S.Id.ToString());
			return false;
		}
		const FVector2D G = Vec2(O, TEXT("group"), FVector2D(1, 1));
		S.Group = FIntPoint(FMath::Max(1, FMath::RoundToInt(G.X)), FMath::Max(1, FMath::RoundToInt(FMath::Max(G.X, G.Y))));
		S.SpeedMps = Vec2(O, TEXT("speedMps"), S.SpeedMps);
		S.LengthM = Num(O, TEXT("lengthM"), S.LengthM);
		S.Weight = Num(O, TEXT("weight"), S.Weight);
		S.DayWeight = Num(O, TEXT("day"), 1.0);
		S.NightWeight = Num(O, TEXT("night"), 1.0);
		S.MinShoreM = Num(O, TEXT("minShoreM"), 0.0);
		S.bRare = Bool(O, TEXT("rare"), false);
		S.Mesh = AssetPath(O, TEXT("mesh"));
		S.SkeletalMesh = AssetPath(O, TEXT("skeletalMesh"));
		S.Anim = AssetPath(O, TEXT("anim"));
		const TArray<double> Rot = Nums(O, TEXT("rotationOffset"));
		if (Rot.Num() >= 3)
		{
			S.RotationOffset = FRotator(Rot[0], Rot[1], Rot[2]);
		}
		S.Fab = Str(O, TEXT("fab"));
		if (S.Id.IsNone() || S.Water.Num() == 0 || S.Kinds.Num() == 0)
		{
			OutError = FString::Printf(TEXT("species '%s' needs an id, water and kinds"), *S.Id.ToString());
			return false;
		}
		Species.Add(MoveTemp(S));
	}
	return true;
}

const FPuffersSeaSpecies* FPuffersSeaLifeConfig::Find(FName Id) const
{
	return Species.FindByPredicate([Id](const FPuffersSeaSpecies& S) { return S.Id == Id; });
}

bool FPuffersSwimConfig::LoadFromString(const FString& Json, FString& OutError)
{
	const TSharedPtr<FJsonObject> Root = ParseObject(Json, OutError);
	if (!Root)
	{
		return false;
	}
	SwimSpeed = Num(Root, TEXT("swimSpeed"), SwimSpeed);
	FastSwimSpeed = Num(Root, TEXT("fastSwimSpeed"), FastSwimSpeed);
	VerticalSpeedScale = Num(Root, TEXT("verticalSpeedScale"), VerticalSpeedScale);
	LookDiveStrength = Num(Root, TEXT("lookDiveStrength"), LookDiveStrength);
	Buoyancy = Num(Root, TEXT("buoyancy"), Buoyancy);
	SurfaceFloatImmersion = Num(Root, TEXT("surfaceFloatImmersion"), SurfaceFloatImmersion);
	EnterSwimImmersion = Num(Root, TEXT("enterSwimImmersion"), EnterSwimImmersion);
	BrakingDeceleration = Num(Root, TEXT("brakingDeceleration"), BrakingDeceleration);
	BreathSeconds = FMath::Max(1.0, Num(Root, TEXT("breathSeconds"), BreathSeconds));
	FastSwimBreathRate = Num(Root, TEXT("fastSwimBreathRate"), FastSwimBreathRate);
	BreathRecoverPerSecond = Num(Root, TEXT("breathRecoverPerSecond"), BreathRecoverPerSecond);
	DrownDamagePerSecond = Num(Root, TEXT("drownDamagePerSecond"), DrownDamagePerSecond);
	HeadUnderwaterMarginCm = Num(Root, TEXT("headUnderwaterMarginCm"), HeadUnderwaterMarginCm);
	DeepPressureStartM = Num(Root, TEXT("deepPressureStartM"), DeepPressureStartM);
	DeepBreathRateAt100M = Num(Root, TEXT("deepBreathRateAt100M"), DeepBreathRateAt100M);

	const TSharedPtr<FJsonObject>* U = nullptr;
	if (Root->TryGetObjectField(TEXT("underwater"), U))
	{
		UnderwaterMaterial = AssetPath(*U, TEXT("material"));
		AmbientLoop = AssetPath(*U, TEXT("ambientLoop"));
		SoundMix = AssetPath(*U, TEXT("soundMix"));
		Bubbles = AssetPath(*U, TEXT("bubbles"));
		Splash = AssetPath(*U, TEXT("splash"));
		SplashSound = AssetPath(*U, TEXT("splashSound"));
		Saturation = Num(*U, TEXT("saturation"), Saturation);
		DarkenPer10M = Num(*U, TEXT("darkenPer10M"), DarkenPer10M);
		MinExposureBias = Num(*U, TEXT("minExposureBias"), MinExposureBias);
		Vignette = Num(*U, TEXT("vignette"), Vignette);
	}
	return true;
}
