#include "World/PuffersIslandSubsystem.h"
#include "Dom/JsonObject.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

DEFINE_LOG_CATEGORY_STATIC(LogPuffersIslands, Log, All);

// ------------------------------------------------------------------------------------------------ parsing
namespace
{
	FVector2D Vec2(const TSharedPtr<FJsonObject>& O, const TCHAR* Field)
	{
		const TArray<TSharedPtr<FJsonValue>>* A = nullptr;
		if (O->TryGetArrayField(Field, A) && A->Num() >= 2)
		{
			return FVector2D((*A)[0]->AsNumber(), (*A)[1]->AsNumber());
		}
		return FVector2D::ZeroVector;
	}

	FVector2D PointOf(const TSharedPtr<FJsonValue>& V)
	{
		const TArray<TSharedPtr<FJsonValue>>& A = V->AsArray();
		return A.Num() >= 2 ? FVector2D(A[0]->AsNumber(), A[1]->AsNumber()) : FVector2D::ZeroVector;
	}

	bool PointInPolygon(const TArray<FVector2D>& Poly, const FVector2D& P)
	{
		bool bInside = false;
		for (int32 i = 0, j = Poly.Num() - 1; i < Poly.Num(); j = i++)
		{
			const FVector2D& A = Poly[i];
			const FVector2D& B = Poly[j];
			if (((A.Y > P.Y) != (B.Y > P.Y)) && (P.X < (B.X - A.X) * (P.Y - A.Y) / (B.Y - A.Y) + A.X))
			{
				bInside = !bInside;
			}
		}
		return bInside;
	}
}

bool PuffersIslands::ParseLotsJson(const FString& Json, TArray<FPuffersIsland>& OutIslands, float& OutSeaLevelCm, float& OutCellM, FString& OutError)
{
	TSharedPtr<FJsonObject> Root;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) || !Root.IsValid())
	{
		OutError = TEXT("not valid JSON");
		return false;
	}
	OutSeaLevelCm = Root->GetNumberField(TEXT("SeaLevelCm"));
	OutCellM = Root->HasField(TEXT("CellM")) ? Root->GetNumberField(TEXT("CellM")) : 20.f;
	const TArray<TSharedPtr<FJsonValue>>* List = nullptr;
	if (!Root->TryGetArrayField(TEXT("Islands"), List))
	{
		OutError = TEXT("no Islands array");
		return false;
	}
	OutIslands.Reset();
	for (const TSharedPtr<FJsonValue>& V : *List)
	{
		const TSharedPtr<FJsonObject> O = V->AsObject();
		FPuffersIsland& I = OutIslands.AddDefaulted_GetRef();
		I.Id = FName(O->GetStringField(TEXT("Id")));
		I.Name = FText::FromString(O->GetStringField(TEXT("Name")));
		I.Kind = FName(O->GetStringField(TEXT("Kind")));
		I.CountyId = FName(O->GetStringField(TEXT("CountyId")));
		I.Biome = FName(O->GetStringField(TEXT("Biome")));
		I.Wind = FName(O->GetStringField(TEXT("Wind")));

		if (const TSharedPtr<FJsonObject> L = O->GetObjectField(TEXT("Landscape")))
		{
			I.Landscape.Heightmap = L->GetStringField(TEXT("Heightmap"));
			I.Landscape.Splat = L->GetStringField(TEXT("Splat"));
			I.Landscape.OriginM = Vec2(L, TEXT("OriginM"));
			I.Landscape.QuadSizeM = L->GetNumberField(TEXT("QuadSizeM"));
			const FVector2D Res = Vec2(L, TEXT("Resolution"));
			const FVector2D Comp = Vec2(L, TEXT("Components"));
			I.Landscape.Resolution = FIntPoint(FMath::RoundToInt(Res.X), FMath::RoundToInt(Res.Y));
			I.Landscape.Components = FIntPoint(FMath::RoundToInt(Comp.X), FMath::RoundToInt(Comp.Y));
			I.Landscape.QuadsPerComponent = L->GetIntegerField(TEXT("QuadsPerComponent"));
			I.Landscape.ZScale = L->GetNumberField(TEXT("ZScale"));
		}
		for (const TSharedPtr<FJsonValue>& MV : O->GetArrayField(TEXT("Landmasses")))
		{
			const TSharedPtr<FJsonObject> M = MV->AsObject();
			I.LandmassIds.Add(FName(M->GetStringField(TEXT("Id"))));
			TArray<FVector2D>& Coast = I.Coastlines.AddDefaulted_GetRef();
			for (const TSharedPtr<FJsonValue>& P : M->GetArrayField(TEXT("CoastM")))
			{
				Coast.Add(PointOf(P));
			}
		}
		for (const TSharedPtr<FJsonValue>& PV : O->GetArrayField(TEXT("Piers")))
		{
			const TSharedPtr<FJsonObject> P = PV->AsObject();
			FPuffersIslandPier& Pier = I.Piers.AddDefaulted_GetRef();
			Pier.FromM = Vec2(P, TEXT("FromM"));
			Pier.ToM = Vec2(P, TEXT("ToM"));
			Pier.FerryFromM = Vec2(P, TEXT("FerryFromM"));
		}
		for (const TSharedPtr<FJsonValue>& BV : O->GetArrayField(TEXT("Footbridges")))
		{
			const TSharedPtr<FJsonObject> B = BV->AsObject();
			FPuffersIslandBridge& Br = I.Footbridges.AddDefaulted_GetRef();
			Br.From = FName(B->GetStringField(TEXT("From")));
			Br.To = FName(B->GetStringField(TEXT("To")));
			Br.FromM = Vec2(B, TEXT("FromM"));
			Br.ToM = Vec2(B, TEXT("ToM"));
		}
		for (const TSharedPtr<FJsonValue>& RV : O->GetArrayField(TEXT("Roads")))
		{
			const TArray<TSharedPtr<FJsonValue>>& R = RV->AsObject()->GetArrayField(TEXT("RectM"));
			if (R.Num() == 4)
			{
				I.Roads.Add(FVector4(R[0]->AsNumber(), R[1]->AsNumber(), R[2]->AsNumber(), R[3]->AsNumber()));
			}
		}
		for (const TSharedPtr<FJsonValue>& LV : O->GetArrayField(TEXT("Lots")))
		{
			const TSharedPtr<FJsonObject> L = LV->AsObject();
			FPuffersIslandLot& Lot = I.Lots.AddDefaulted_GetRef();
			Lot.LotId = FName(L->GetStringField(TEXT("LotId")));
			Lot.PlotId = FName(L->GetStringField(TEXT("PlotId")));
			Lot.IslandId = I.Id;
			Lot.Cells = L->GetIntegerField(TEXT("Cells"));
			Lot.SizeClass = FName(L->GetStringField(TEXT("SizeClass")));
			const TArray<TSharedPtr<FJsonValue>>& R = L->GetArrayField(TEXT("RectM"));
			if (R.Num() == 4)
			{
				Lot.MinM = FVector2D(R[0]->AsNumber(), R[1]->AsNumber());
				Lot.MaxM = FVector2D(R[2]->AsNumber(), R[3]->AsNumber());
			}
			Lot.PadHeightM = L->GetNumberField(TEXT("PadHeightM"));
			Lot.bBeachfront = L->GetBoolField(TEXT("Beachfront"));
			Lot.bPrivate = L->GetBoolField(TEXT("Private"));
			Lot.Price = L->GetIntegerField(TEXT("Price"));
			Lot.MaxBuildings = L->GetIntegerField(TEXT("MaxBuildings"));
		}
		if (const TSharedPtr<FJsonObject> S = O->GetObjectField(TEXT("Stats")))
		{
			I.LandKm2 = S->GetNumberField(TEXT("LandKm2"));
		}
	}
	return true;
}

FVector PuffersIslands::MapToWorld(const FVector2D& MapM, const FVector2D& OriginOnMapM, float ZCm)
{
	const FVector2D D = (MapM - OriginOnMapM) * 100.0;
	return FVector(D.X, D.Y, ZCm);
}

FVector2D PuffersIslands::WorldToMap(const FVector& World, const FVector2D& OriginOnMapM)
{
	return OriginOnMapM + FVector2D(World.X, World.Y) / 100.0;
}

FIntPoint PuffersIslands::CellOf(const FVector2D& MapM, float CellM)
{
	return FIntPoint(FMath::FloorToInt(MapM.X / CellM), FMath::FloorToInt(MapM.Y / CellM));
}

// ------------------------------------------------------------------------------------------------ subsystem
FString UPuffersIslandSubsystem::LotsJsonPath()
{
	return FPaths::ProjectContentDir() / TEXT("Data/World/Islands/Generated/IslandLots.json");
}

void UPuffersIslandSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	LoadMapOrigin();
	Reload();
}

void UPuffersIslandSubsystem::LoadMapOrigin()
{
	// Same origin as the world map, so islands line up with it.
	FString Json;
	TSharedPtr<FJsonObject> Root;
	if (FFileHelper::LoadFileToString(Json, *(FPaths::ProjectContentDir() / TEXT("Data/Map/MapConfig.json")))
		&& FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) && Root.IsValid())
	{
		const TArray<TSharedPtr<FJsonValue>>* A = nullptr;
		if (Root->TryGetArrayField(TEXT("worldOriginOnMapM"), A) && A->Num() >= 2)
		{
			OriginOnMapM = FVector2D((*A)[0]->AsNumber(), (*A)[1]->AsNumber());
		}
	}
}

bool UPuffersIslandSubsystem::Reload()
{
	Islands.Reset();
	LotIndex.Reset();
	CellIndex.Reset();
	FString Json, Error;
	if (!FFileHelper::LoadFileToString(Json, *LotsJsonPath()))
	{
		UE_LOG(LogPuffersIslands, Warning, TEXT("No island data at %s (run Scripts/islands/make_islands.py)"), *LotsJsonPath());
		return false;
	}
	if (!PuffersIslands::ParseLotsJson(Json, Islands, SeaLevelCm, CellM, Error))
	{
		UE_LOG(LogPuffersIslands, Error, TEXT("IslandLots.json: %s"), *Error);
		return false;
	}
	int32 NumLots = 0;
	for (int32 i = 0; i < Islands.Num(); ++i)
	{
		for (int32 l = 0; l < Islands[i].Lots.Num(); ++l)
		{
			const FPuffersIslandLot& Lot = Islands[i].Lots[l];
			LotIndex.Add(Lot.LotId, FIntPoint(i, l));
			const FIntPoint A = PuffersIslands::CellOf(Lot.MinM + FVector2D(0.5), CellM);
			const FIntPoint B = PuffersIslands::CellOf(Lot.MaxM - FVector2D(0.5), CellM);
			for (int32 y = A.Y; y <= B.Y; ++y)
			{
				for (int32 x = A.X; x <= B.X; ++x)
				{
					CellIndex.Add(FIntPoint(x, y), FIntPoint(i, l));
				}
			}
			++NumLots;
		}
	}
	UE_LOG(LogPuffersIslands, Log, TEXT("Loaded %d islands, %d lots"), Islands.Num(), NumLots);
	return true;
}

const FPuffersIsland* UPuffersIslandSubsystem::FindIsland(FName IslandId) const
{
	return Islands.FindByPredicate([IslandId](const FPuffersIsland& I) { return I.Id == IslandId; });
}

const FPuffersIslandLot* UPuffersIslandSubsystem::FindLot(FName LotId) const
{
	const FIntPoint* At = LotIndex.Find(LotId);
	return At ? &Islands[At->X].Lots[At->Y] : nullptr;
}

const FPuffersIslandLot* UPuffersIslandSubsystem::FindLotAt(const FVector& WorldLocation) const
{
	const FIntPoint* At = CellIndex.Find(PuffersIslands::CellOf(WorldToMap(WorldLocation), CellM));
	return At ? &Islands[At->X].Lots[At->Y] : nullptr;
}

bool UPuffersIslandSubsystem::GetLotAt(const FVector& WorldLocation, FPuffersIslandLot& OutLot) const
{
	if (const FPuffersIslandLot* Lot = FindLotAt(WorldLocation))
	{
		OutLot = *Lot;
		return true;
	}
	return false;
}

bool UPuffersIslandSubsystem::GetLot(FName LotId, FPuffersIslandLot& OutLot) const
{
	if (const FPuffersIslandLot* Lot = FindLot(LotId))
	{
		OutLot = *Lot;
		return true;
	}
	return false;
}

FName UPuffersIslandSubsystem::GetIslandAt(const FVector& WorldLocation) const
{
	const FVector2D M = WorldToMap(WorldLocation);
	for (const FPuffersIsland& I : Islands)
	{
		for (const TArray<FVector2D>& Coast : I.Coastlines)
		{
			if (PointInPolygon(Coast, M))
			{
				return I.Id;
			}
		}
	}
	return NAME_None;
}

FVector UPuffersIslandSubsystem::GetLotWorldCenter(FName LotId) const
{
	const FPuffersIslandLot* Lot = FindLot(LotId);
	return Lot ? MapToWorld(Lot->CenterM(), Lot->PadHeightM) : FVector::ZeroVector;
}

FVector UPuffersIslandSubsystem::GetPierWorldLocation(FName IslandId) const
{
	const FPuffersIsland* I = FindIsland(IslandId);
	return I && I->Piers.Num() ? MapToWorld(I->Piers[0].FromM, 3.f) : FVector::ZeroVector;
}

FVector UPuffersIslandSubsystem::MapToWorld(const FVector2D& MapM, float HeightM) const
{
	return PuffersIslands::MapToWorld(MapM, OriginOnMapM, SeaLevelCm + HeightM * 100.f);
}

FVector2D UPuffersIslandSubsystem::WorldToMap(const FVector& World) const
{
	return PuffersIslands::WorldToMap(World, OriginOnMapM);
}

FString UPuffersIslandSubsystem::Describe() const
{
	FString Out = FString::Printf(TEXT("%d islands (sea level %.0f cm, %g m cells, map origin %.0f,%.0f)\n"),
		Islands.Num(), SeaLevelCm, CellM, OriginOnMapM.X, OriginOnMapM.Y);
	for (const FPuffersIsland& I : Islands)
	{
		Out += FString::Printf(TEXT("  %-11s %-22s %.2f km2  %4d lots  landscape %dx%d @ %g m\n"), *I.Id.ToString(),
			*I.Name.ToString(), I.LandKm2, I.Lots.Num(), I.Landscape.Resolution.X, I.Landscape.Resolution.Y, I.Landscape.QuadSizeM);
	}
	return Out;
}

static FAutoConsoleCommandWithWorld GPuffersIslandsInfo(
	TEXT("puffers.Islands.Info"),
	TEXT("List the ocean islands and how many lots each has."),
	FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
	{
		if (const UPuffersIslandSubsystem* Islands = World ? World->GetSubsystem<UPuffersIslandSubsystem>() : nullptr)
		{
			UE_LOG(LogPuffersIslands, Display, TEXT("%s"), *Islands->Describe());
		}
	}));

static FAutoConsoleCommandWithWorldAndArgs GPuffersIslandsGoto(
	TEXT("puffers.Islands.Goto"),
	TEXT("puffers.Islands.Goto <IslandId|LotId>: teleport the player to an island's pier or onto a lot."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		const UPuffersIslandSubsystem* Islands = World ? World->GetSubsystem<UPuffersIslandSubsystem>() : nullptr;
		APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
		if (!Islands || !PC || !PC->GetPawn() || Args.Num() == 0)
		{
			return;
		}
		const FName Id(*Args[0]);
		FVector Target = Islands->FindLot(Id) ? Islands->GetLotWorldCenter(Id) : Islands->GetPierWorldLocation(Id);
		if (Target.IsZero())
		{
			UE_LOG(LogPuffersIslands, Warning, TEXT("No island or lot called %s"), *Args[0]);
			return;
		}
		PC->GetPawn()->TeleportTo(Target + FVector(0, 0, 200), PC->GetPawn()->GetActorRotation());
	}));
