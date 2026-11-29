#include "World/PuffersIslandRules.h"
#include "Career/PuffersHousingTypes.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

DEFINE_LOG_CATEGORY(LogPuffersIslands);

namespace
{
	TSharedPtr<FJsonObject> ParseRoot(const FString& Json, FString& OutError)
	{
		TSharedPtr<FJsonObject> Root;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
		if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
		{
			OutError = Reader->GetErrorMessage();
			return nullptr;
		}
		return Root;
	}

	FVector2D ReadVec2(const TArray<TSharedPtr<FJsonValue>>* Arr)
	{
		if (Arr && Arr->Num() >= 2)
		{
			return FVector2D((*Arr)[0]->AsNumber(), (*Arr)[1]->AsNumber());
		}
		return FVector2D::ZeroVector;
	}

	TArray<FVector2D> ReadFlatPoints(const TArray<TSharedPtr<FJsonValue>>* Arr)
	{
		TArray<FVector2D> Out;
		if (Arr)
		{
			for (int32 i = 0; i + 1 < Arr->Num(); i += 2)
			{
				Out.Add(FVector2D((*Arr)[i]->AsNumber(), (*Arr)[i + 1]->AsNumber()));
			}
		}
		return Out;
	}

	// Even-odd rule. Local so the island code doesn't need the world map module.
	bool PointInRing(const FVector2D& P, const TArray<FVector2D>& Ring)
	{
		bool bInside = false;
		for (int32 i = 0, j = Ring.Num() - 1; i < Ring.Num(); j = i++)
		{
			const FVector2D& A = Ring[i];
			const FVector2D& B = Ring[j];
			if ((A.Y > P.Y) != (B.Y > P.Y) && P.X < (B.X - A.X) * (P.Y - A.Y) / (B.Y - A.Y) + A.X)
			{
				bInside = !bInside;
			}
		}
		return bInside;
	}

	FName CountyIdFromPlan(const FString& Plan)
	{
		// Plan uses lower case ("coast"); career data uses "Coast".
		if (Plan.IsEmpty())
		{
			return NAME_None;
		}
		return FName(Plan.Left(1).ToUpper() + Plan.Mid(1));
	}
}

void FPuffersIslandDataSet::RebuildIndex()
{
	CellToLot.Reset();
	LotIndex.Reset();
	for (int32 i = 0; i < Lots.Num(); ++i)
	{
		const FPuffersIslandLot& L = Lots[i];
		LotIndex.Add(L.LotId, i);
		for (int32 y = 0; y < L.Size.Y; ++y)
		{
			for (int32 x = 0; x < L.Size.X; ++x)
			{
				CellToLot.Add(FIntPoint(L.Cell.X + x, L.Cell.Y + y), i);
			}
		}
	}
	for (FPuffersIsland& I : Islands)
	{
		I.LotCount = 0;
	}
	for (const FPuffersIslandLot& L : Lots)
	{
		if (FPuffersIsland* I = Islands.FindByPredicate([&L](const FPuffersIsland& X) { return X.Id == L.IslandId; }))
		{
			++I->LotCount;
		}
	}
}

bool FPuffersIslandRules::ParseIslands(const FString& Json, FPuffersIslandDataSet& Out, FString& OutError)
{
	const TSharedPtr<FJsonObject> Root = ParseRoot(Json, OutError);
	if (!Root)
	{
		return false;
	}
	Out.CellM = Root->HasField(TEXT("cellM")) ? Root->GetNumberField(TEXT("cellM")) : 20.0;
	const TArray<TSharedPtr<FJsonValue>>* Origin = nullptr;
	if (Root->TryGetArrayField(TEXT("worldOriginMapM"), Origin))
	{
		Out.WorldOriginMapM = ReadVec2(Origin);
	}

	Out.Islands.Reset();
	const TArray<TSharedPtr<FJsonValue>>* Islands = nullptr;
	if (!Root->TryGetArrayField(TEXT("islands"), Islands))
	{
		OutError = TEXT("no islands array");
		return false;
	}
	for (const TSharedPtr<FJsonValue>& V : *Islands)
	{
		const TSharedPtr<FJsonObject> O = V->AsObject();
		if (!O)
		{
			continue;
		}
		FPuffersIsland& I = Out.Islands.AddDefaulted_GetRef();
		I.Id = FName(O->GetStringField(TEXT("id")));
		I.Name = O->GetStringField(TEXT("name"));
		I.Size = FName(O->GetStringField(TEXT("size")));
		I.CountyId = CountyIdFromPlan(O->GetStringField(TEXT("county")));
		I.Biome = FName(O->GetStringField(TEXT("biome")));
		I.PeakM = O->GetNumberField(TEXT("peakM"));
		I.AreaKm2 = O->GetNumberField(TEXT("areaKm2"));
		I.Notes = O->GetStringField(TEXT("notes"));
		const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
		if (O->TryGetArrayField(TEXT("centerMapM"), Arr))
		{
			I.CenterMapM = ReadVec2(Arr);
		}
		if (O->TryGetArrayField(TEXT("townMapM"), Arr))
		{
			I.bHasTown = true;
			I.TownMapM = ReadVec2(Arr);
		}
		if (O->TryGetArrayField(TEXT("access"), Arr))
		{
			for (const TSharedPtr<FJsonValue>& A : *Arr)
			{
				I.Access.Add(A->AsString());
			}
		}
		if (O->TryGetArrayField(TEXT("parts"), Arr))
		{
			for (const TSharedPtr<FJsonValue>& P : *Arr)
			{
				const TSharedPtr<FJsonObject> PO = P->AsObject();
				const TArray<TSharedPtr<FJsonValue>>* Ring = nullptr;
				if (!PO || !PO->TryGetArrayField(TEXT("outlineMapM"), Ring))
				{
					continue;
				}
				FPuffersIslandPart& Part = I.Parts.AddDefaulted_GetRef();
				Part.Outline = ReadFlatPoints(Ring);
				Part.AreaKm2 = PO->GetNumberField(TEXT("areaKm2"));
				Part.Bounds = FBox2D(Part.Outline);
			}
		}
	}

	Out.Bridges.Reset();
	const TArray<TSharedPtr<FJsonValue>>* Bridges = nullptr;
	if (Root->TryGetArrayField(TEXT("bridges"), Bridges))
	{
		for (const TSharedPtr<FJsonValue>& V : *Bridges)
		{
			const TSharedPtr<FJsonObject> O = V->AsObject();
			const TArray<TSharedPtr<FJsonValue>>* Pts = nullptr;
			if (O && O->TryGetArrayField(TEXT("pointsMapM"), Pts))
			{
				FPuffersIslandBridge& B = Out.Bridges.AddDefaulted_GetRef();
				B.Id = FName(O->GetStringField(TEXT("id")));
				B.Name = O->GetStringField(TEXT("name"));
				B.PointsMapM = ReadFlatPoints(Pts);
			}
		}
	}

	Out.Ferries.Reset();
	const TArray<TSharedPtr<FJsonValue>>* Ferries = nullptr;
	if (Root->TryGetArrayField(TEXT("ferries"), Ferries))
	{
		for (const TSharedPtr<FJsonValue>& V : *Ferries)
		{
			const TSharedPtr<FJsonObject> O = V->AsObject();
			if (!O)
			{
				continue;
			}
			FPuffersIslandFerry& F = Out.Ferries.AddDefaulted_GetRef();
			F.Id = FName(O->GetStringField(TEXT("id")));
			F.FromPier = FName(O->GetStringField(TEXT("from")));
			F.ToIsland = FName(O->GetStringField(TEXT("to")));
			const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
			if (O->TryGetArrayField(TEXT("pierMapM"), Arr)) { F.PierMapM = ReadVec2(Arr); }
			if (O->TryGetArrayField(TEXT("dockMapM"), Arr)) { F.DockMapM = ReadVec2(Arr); }
		}
	}
	return Out.Islands.Num() > 0;
}

bool FPuffersIslandRules::ParseLots(const FString& Json, FPuffersIslandDataSet& Out, FString& OutError)
{
	const TSharedPtr<FJsonObject> Root = ParseRoot(Json, OutError);
	if (!Root)
	{
		return false;
	}
	const TArray<TSharedPtr<FJsonValue>>* Lots = nullptr;
	if (!Root->TryGetArrayField(TEXT("lots"), Lots))
	{
		OutError = TEXT("no lots array");
		return false;
	}
	Out.Lots.Reset(Lots->Num());
	for (const TSharedPtr<FJsonValue>& V : *Lots)
	{
		const TSharedPtr<FJsonObject> O = V->AsObject();
		if (!O)
		{
			continue;
		}
		FPuffersIslandLot& L = Out.Lots.AddDefaulted_GetRef();
		L.LotId = FName(O->GetStringField(TEXT("lotId")));
		L.IslandId = FName(O->GetStringField(TEXT("islandId")));
		const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
		if (O->TryGetArrayField(TEXT("cell"), Arr) && Arr->Num() >= 2)
		{
			L.Cell = FIntPoint((int32)(*Arr)[0]->AsNumber(), (int32)(*Arr)[1]->AsNumber());
		}
		if (O->TryGetArrayField(TEXT("size"), Arr) && Arr->Num() >= 2)
		{
			L.Size = FIntPoint(FMath::Max(1, (int32)(*Arr)[0]->AsNumber()), FMath::Max(1, (int32)(*Arr)[1]->AsNumber()));
		}
		L.Cells = L.Size.X * L.Size.Y;
		L.Class = FName(O->GetStringField(TEXT("cls")));
		L.bWaterfront = O->GetBoolField(TEXT("waterfront"));
		L.bTown = O->GetBoolField(TEXT("town"));
		L.Price = (int32)O->GetNumberField(TEXT("price"));
		L.MonthlyFeeLabel = O->GetStringField(TEXT("fee"));
		if (O->TryGetArrayField(TEXT("uses"), Arr))
		{
			for (const TSharedPtr<FJsonValue>& U : *Arr)
			{
				L.AllowedUses.Add(FName(U->AsString()));
			}
		}
	}
	return true;
}

bool FPuffersIslandRules::LoadFromContent(FPuffersIslandDataSet& Out, FString& OutError)
{
	const FString Dir = FPaths::ProjectContentDir() / TEXT("Data/World/Islands");
	FString IslandsJson, LotsJson;
	if (!FFileHelper::LoadFileToString(IslandsJson, *(Dir / TEXT("Islands.json"))))
	{
		OutError = TEXT("missing Data/World/Islands/Islands.json");
		return false;
	}
	if (!ParseIslands(IslandsJson, Out, OutError))
	{
		return false;
	}
	if (FFileHelper::LoadFileToString(LotsJson, *(Dir / TEXT("IslandLots.json"))))
	{
		if (!ParseLots(LotsJson, Out, OutError))
		{
			return false;
		}
	}
	Out.RebuildIndex();
	return true;
}

FIntPoint FPuffersIslandRules::CellAt(const FVector2D& MapM, double CellM)
{
	return FIntPoint(FMath::FloorToInt(MapM.X / CellM), FMath::FloorToInt(MapM.Y / CellM));
}

FVector2D FPuffersIslandRules::WorldToMap(const FVector& World, const FVector2D& OriginMapM)
{
	return FVector2D(World.X / 100.0 + OriginMapM.X, World.Y / 100.0 + OriginMapM.Y);
}

FVector FPuffersIslandRules::MapToWorld(const FVector2D& MapM, const FVector2D& OriginMapM, double Z)
{
	return FVector((MapM.X - OriginMapM.X) * 100.0, (MapM.Y - OriginMapM.Y) * 100.0, Z);
}

int32 FPuffersIslandRules::FindIslandAt(const FPuffersIslandDataSet& Data, const FVector2D& MapM, int32* OutPart)
{
	for (int32 i = 0; i < Data.Islands.Num(); ++i)
	{
		const TArray<FPuffersIslandPart>& Parts = Data.Islands[i].Parts;
		for (int32 p = 0; p < Parts.Num(); ++p)
		{
			if (Parts[p].Bounds.IsInside(MapM) && PointInRing(MapM, Parts[p].Outline))
			{
				if (OutPart)
				{
					*OutPart = p;
				}
				return i;
			}
		}
	}
	return INDEX_NONE;
}

const FPuffersIslandLot* FPuffersIslandRules::FindLotAt(const FPuffersIslandDataSet& Data, const FVector2D& MapM)
{
	const int32* Index = Data.CellToLot.Find(CellAt(MapM, Data.CellM));
	return Index ? &Data.Lots[*Index] : nullptr;
}

const FPuffersIslandLot* FPuffersIslandRules::FindLot(const FPuffersIslandDataSet& Data, FName LotId)
{
	const int32* Index = Data.LotIndex.Find(LotId);
	return Index ? &Data.Lots[*Index] : nullptr;
}

bool FPuffersIslandRules::IsFootprintOnLot(const FPuffersIslandDataSet& Data, FName LotId, const FBox2D& FootprintMapM)
{
	const FPuffersIslandLot* Lot = FindLot(Data, LotId);
	if (!Lot || !FootprintMapM.bIsValid)
	{
		return false;
	}
	const FBox2D B = Lot->GetBoundsMapM(Data.CellM);
	return FootprintMapM.Min.X >= B.Min.X && FootprintMapM.Min.Y >= B.Min.Y && FootprintMapM.Max.X <= B.Max.X && FootprintMapM.Max.Y <= B.Max.Y;
}

int32 FPuffersIslandRules::MaxBuildingsForCells(int32 Cells)
{
	return Cells <= 2 ? 2 : Cells <= 4 ? 3 : Cells <= 8 ? 4 : Cells <= 24 ? 6 : Cells <= 48 ? 8 : 10;
}

FPuffersPlotListing FPuffersIslandRules::MakePlotListing(const FPuffersIslandDataSet& Data, const FPuffersIslandLot& Lot)
{
	FPuffersPlotListing P;
	P.PlotId = Lot.LotId;
	const FPuffersIsland* Island = Data.Islands.FindByPredicate([&Lot](const FPuffersIsland& I) { return I.Id == Lot.IslandId; });
	P.CountyId = Island ? Island->CountyId : FName(TEXT("Coast"));
	P.Cells = Lot.Cells;
	P.Price = Lot.Price;
	P.MaxBuildings = MaxBuildingsForCells(Lot.Cells);
	P.AllowedUses = Lot.AllowedUses;
	P.MonthlyFeeLabel = Lot.MonthlyFeeLabel;
	P.BuildZoneLotId = Lot.LotId;
	return P;
}

int32 FPuffersIslandRules::AppendPlotListings(const FPuffersIslandDataSet& Data, TArray<FPuffersPlotListing>& InOutPlots)
{
	TSet<FName> Existing;
	for (const FPuffersPlotListing& P : InOutPlots)
	{
		Existing.Add(P.PlotId);
	}
	int32 Added = 0;
	for (const FPuffersIslandLot& L : Data.Lots)
	{
		if (!Existing.Contains(L.LotId))
		{
			InOutPlots.Add(MakePlotListing(Data, L));
			++Added;
		}
	}
	return Added;
}

TArray<FString> FPuffersIslandRules::Validate(const FPuffersIslandDataSet& Data)
{
	TArray<FString> Problems;
	TSet<FName> Ids;
	TMap<FIntPoint, FName> Seen;
	for (const FPuffersIslandLot& L : Data.Lots)
	{
		bool bDup = false;
		Ids.Add(L.LotId, &bDup);
		if (bDup)
		{
			Problems.Add(FString::Printf(TEXT("duplicate lot id %s"), *L.LotId.ToString()));
		}
		const FPuffersIsland* Island = Data.Islands.FindByPredicate([&L](const FPuffersIsland& I) { return I.Id == L.IslandId; });
		if (!Island)
		{
			Problems.Add(FString::Printf(TEXT("%s: unknown island %s"), *L.LotId.ToString(), *L.IslandId.ToString()));
			continue;
		}
		const FBox2D B = L.GetBoundsMapM(Data.CellM);
		int32 Part = INDEX_NONE;
		for (const FVector2D& Corner : { B.Min, B.Max, FVector2D(B.Min.X, B.Max.Y), FVector2D(B.Max.X, B.Min.Y) })
		{
			const int32 At = FindIslandAt(Data, Corner, &Part);
			if (At == INDEX_NONE || Data.Islands[At].Id != L.IslandId)
			{
				Problems.Add(FString::Printf(TEXT("%s: corner (%.0f, %.0f) is not on %s"), *L.LotId.ToString(), Corner.X, Corner.Y, *L.IslandId.ToString()));
				break;
			}
		}
		for (int32 y = 0; y < L.Size.Y; ++y)
		{
			for (int32 x = 0; x < L.Size.X; ++x)
			{
				const FIntPoint C(L.Cell.X + x, L.Cell.Y + y);
				if (const FName* Other = Seen.Find(C))
				{
					Problems.Add(FString::Printf(TEXT("%s overlaps %s at cell (%d, %d)"), *L.LotId.ToString(), *Other->ToString(), C.X, C.Y));
				}
				else
				{
					Seen.Add(C, L.LotId);
				}
			}
		}
	}
	return Problems;
}
