#include "World/PuffersIslandBuilder.h"
#include "Building/PuffersBuildActors.h"
#include "Components/BoxComponent.h"
#include "Dom/JsonObject.h"
#include "Engine/Engine.h"
#include "Engine/TargetPoint.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "World/PuffersIslandSubsystem.h"

#if WITH_EDITOR
#include "Landscape.h"
#include "LandscapeInfo.h"
#include "LandscapeProxy.h"
#include "LandscapeSubsystem.h"
#include "LandscapeConfigHelper.h"
#include "Materials/MaterialInterface.h"
#endif

DEFINE_LOG_CATEGORY_STATIC(LogPuffersIslandBuild, Log, All);

namespace
{
	FName IslandTag(FName Id) { return FName(*FString::Printf(TEXT("Island_%s"), *Id.ToString())); }
	const FName AnyIslandTag(TEXT("PuffersIsland"));
	const FName PCGExcludeTag(TEXT("PCG_Exclude"));
}

bool UPuffersIslandBuilder::LoadHeightmap(const FString& Path, int32 ExpectedX, int32 ExpectedY, TArray<uint16>& OutData, FString& OutError)
{
	TArray<uint8> File;
	if (!FFileHelper::LoadFileToArray(File, *Path))
	{
		OutError = FString::Printf(TEXT("can't read %s"), *Path);
		return false;
	}
	IImageWrapperModule& Images = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
	const TSharedPtr<IImageWrapper> Png = Images.CreateImageWrapper(EImageFormat::PNG);
	if (!Png.IsValid() || !Png->SetCompressed(File.GetData(), File.Num()))
	{
		OutError = TEXT("not a PNG");
		return false;
	}
	if (Png->GetWidth() != ExpectedX || Png->GetHeight() != ExpectedY)
	{
		OutError = FString::Printf(TEXT("heightmap is %dx%d, expected %dx%d"), (int32)Png->GetWidth(), (int32)Png->GetHeight(), ExpectedX, ExpectedY);
		return false;
	}
	TArray<uint8> Raw;
	if (!Png->GetRaw(ERGBFormat::Gray, 16, Raw) || Raw.Num() != ExpectedX * ExpectedY * 2)
	{
		OutError = TEXT("heightmap must be 16-bit greyscale");
		return false;
	}
	OutData.SetNumUninitialized(ExpectedX * ExpectedY);
	FMemory::Memcpy(OutData.GetData(), Raw.GetData(), Raw.Num());
	return true;
}

FString UPuffersIslandBuilder::LandscapeMaterialPath()
{
	FString Json;
	TSharedPtr<FJsonObject> Root;
	if (FFileHelper::LoadFileToString(Json, *(FPaths::ProjectContentDir() / TEXT("Data/World/Islands/Islands.json")))
		&& FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) && Root.IsValid())
	{
		return Root->GetStringField(TEXT("LandscapeMaterial"));
	}
	return FString();
}

int32 UPuffersIslandBuilder::ClearIslands(UObject* WorldContext, FName IslandId)
{
	UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContext, EGetWorldErrorMode::LogAndReturnNull) : nullptr;
	if (!World)
	{
		return 0;
	}
	const FName Tag = IslandId.IsNone() ? AnyIslandTag : IslandTag(IslandId);
	TArray<AActor*> Doomed;
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		if (It->ActorHasTag(Tag))
		{
			Doomed.Add(*It);
		}
	}
	for (AActor* A : Doomed)
	{
		World->DestroyActor(A);
	}
	return Doomed.Num();
}

int32 UPuffersIslandBuilder::BuildIslands(UObject* WorldContext, FName IslandId, bool bRebuild)
{
#if WITH_EDITOR
	UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContext, EGetWorldErrorMode::LogAndReturnNull) : nullptr;
	UPuffersIslandSubsystem* Islands = World ? World->GetSubsystem<UPuffersIslandSubsystem>() : nullptr;
	if (!Islands || World->IsGameWorld())
	{
		UE_LOG(LogPuffersIslandBuild, Error, TEXT("Run puffers.Islands.Build in the editor (not in PIE) with the world map level open."));
		return 0;
	}
	Islands->Reload();
	int32 Built = 0;
	for (const FPuffersIsland& Island : Islands->GetIslands())
	{
		if (!IslandId.IsNone() && Island.Id != IslandId)
		{
			continue;
		}
		if (bRebuild)
		{
			ClearIslands(World, Island.Id);
		}
		FString Error;
		if (BuildOne(World, Island, Islands->GetOriginOnMapM(), Islands->GetSeaLevelCm(), Error))
		{
			++Built;
		}
		else
		{
			UE_LOG(LogPuffersIslandBuild, Error, TEXT("%s: %s"), *Island.Id.ToString(), *Error);
		}
	}
	UE_LOG(LogPuffersIslandBuild, Display, TEXT("Built %d island(s). Next: run Scripts/islands/dress_islands.py, then save the level."), Built);
	return Built;
#else
	return 0;
#endif
}

#if WITH_EDITOR
bool UPuffersIslandBuilder::BuildOne(UWorld* World, const FPuffersIsland& Island, const FVector2D& OriginOnMapM, float SeaLevelCm, FString& OutError)
{
	const FPuffersIslandLandscape& L = Island.Landscape;
	const FString Dir = FPaths::ProjectContentDir() / TEXT("Data/World/Islands");
	TArray<uint16> Heights;
	if (!LoadHeightmap(Dir / L.Heightmap, L.Resolution.X, L.Resolution.Y, Heights, OutError))
	{
		return false;
	}
	const FName Tag = IslandTag(Island.Id);
	const FName Folder(*FString::Printf(TEXT("Islands/%s"), *Island.Id.ToString()));

	// ---- Landscape. Its first vertex sits on the landscape origin; 32768 in the heightmap = the actor's Z.
	const FVector Location = PuffersIslands::MapToWorld(L.OriginM, OriginOnMapM, SeaLevelCm);
	FActorSpawnParameters Params;
	Params.Name = MakeUniqueObjectName(World->PersistentLevel, ALandscape::StaticClass(), FName(*FString::Printf(TEXT("Landscape_%s"), *Island.Id.ToString())));
	ALandscape* Landscape = World->SpawnActor<ALandscape>(Location, FRotator::ZeroRotator, Params);
	if (!Landscape)
	{
		OutError = TEXT("couldn't spawn a Landscape");
		return false;
	}
	Landscape->SetActorScale3D(FVector(L.QuadSizeM * 100.f, L.QuadSizeM * 100.f, L.ZScale));
	Landscape->bCanHaveLayersContent = true;
	const FString MaterialPath = LandscapeMaterialPath();
	if (!MaterialPath.IsEmpty())
	{
		Landscape->LandscapeMaterial = Cast<UMaterialInterface>(FSoftObjectPath(MaterialPath).TryLoad());
	}

	TMap<FGuid, TArray<uint16>> HeightPerLayer;
	HeightPerLayer.Add(FGuid(), MoveTemp(Heights));
	TMap<FGuid, TArray<FLandscapeImportLayerInfo>> MaterialPerLayer;
	MaterialPerLayer.Add(FGuid(), TArray<FLandscapeImportLayerInfo>());
	// 1 section of QuadsPerComponent quads per component, the same layout the Landscape tool's "New" uses.
	Landscape->Import(FGuid::NewGuid(), 0, 0, L.Resolution.X - 1, L.Resolution.Y - 1, 1, L.QuadsPerComponent,
		HeightPerLayer, nullptr, MaterialPerLayer, ELandscapeImportAlphamapType::Additive);

	Landscape->SetActorLabel(FString::Printf(TEXT("Island_%s_Landscape"), *Island.Id.ToString()));
	Landscape->SetFolderPath(Folder);
	Landscape->Tags.Append({ Tag, AnyIslandTag });
	if (ULandscapeInfo* Info = Landscape->GetLandscapeInfo())
	{
		Info->UpdateLayerInfoMap(Landscape);
		// World Partition maps split the landscape into streaming proxies like the Landscape tool does.
		if (ULandscapeSubsystem* LS = World->GetSubsystem<ULandscapeSubsystem>(); LS && LS->IsGridBased())
		{
			FLandscapeConfigHelper::ChangeGridSize(Info, 2);
		}
	}

	// ---- One build zone per lot.
	for (const FPuffersIslandLot& Lot : Island.Lots)
	{
		const FVector2D Half = (Lot.MaxM - Lot.MinM) * 50.0;  // cm
		const FVector Center = PuffersIslands::MapToWorld(Lot.CenterM(), OriginOnMapM, SeaLevelCm + Lot.PadHeightM * 100.f + 1500.f);
		APuffersBuildZone* Zone = World->SpawnActor<APuffersBuildZone>(Center, FRotator::ZeroRotator);
		if (!Zone)
		{
			continue;
		}
		Zone->Bounds->SetBoxExtent(FVector(Half.X, Half.Y, 1700.f));  // pad - 2 m to pad + 32 m
		Zone->ZoneId = Lot.LotId;
		Zone->DisplayName = FText::Format(NSLOCTEXT("PuffersIslands", "LotName", "{0} lot {1}"), Island.Name, FText::FromName(Lot.LotId));
		Zone->MaxPieces = FMath::Clamp(Lot.Cells * 40, 80, 1200);
		Zone->Tags.Append({ Tag, AnyIslandTag, PCGExcludeTag, FName(TEXT("IslandLot")), Lot.SizeClass });
		Zone->SetActorLabel(Lot.LotId.ToString());
		Zone->SetFolderPath(FName(*FString::Printf(TEXT("%s/Lots"), *Folder.ToString())));
	}

	// ---- Pier and footbridge markers for the dressing script.
	auto Marker = [&](const FVector2D& A, const FVector2D& B, const TCHAR* Kind, const FString& Label)
	{
		const FVector WA = PuffersIslands::MapToWorld(A, OriginOnMapM, SeaLevelCm + 250.f);
		const FVector WB = PuffersIslands::MapToWorld(B, OriginOnMapM, SeaLevelCm + 250.f);
		ATargetPoint* P = World->SpawnActor<ATargetPoint>(WA, (WB - WA).Rotation());
		if (P)
		{
			P->Tags.Append({ Tag, AnyIslandTag, PCGExcludeTag, FName(Kind) });
			P->Tags.Add(FName(*FString::Printf(TEXT("LengthCm=%d"), FMath::RoundToInt(FVector::Dist(WA, WB))))) ;
			P->SetActorLabel(Label);
			P->SetFolderPath(Folder);
		}
	};
	for (int32 i = 0; i < Island.Piers.Num(); ++i)
	{
		Marker(Island.Piers[i].FromM, Island.Piers[i].ToM, TEXT("IslandPier"), FString::Printf(TEXT("%s_Pier%d"), *Island.Id.ToString(), i));
	}
	for (const FPuffersIslandBridge& B : Island.Footbridges)
	{
		Marker(B.FromM, B.ToM, TEXT("IslandBridge"), FString::Printf(TEXT("%s_Bridge_%s_%s"), *Island.Id.ToString(), *B.From.ToString(), *B.To.ToString()));
	}
	UE_LOG(LogPuffersIslandBuild, Display, TEXT("%s: landscape %dx%d, %d lots, %d piers, %d footbridges"), *Island.Id.ToString(),
		L.Resolution.X, L.Resolution.Y, Island.Lots.Num(), Island.Piers.Num(), Island.Footbridges.Num());
	return true;
}
#endif

static FAutoConsoleCommandWithWorldAndArgs GPuffersIslandsBuild(
	TEXT("puffers.Islands.Build"),
	TEXT("puffers.Islands.Build [IslandId|all] [keep]: build island landscapes, lot build zones and pier markers in the open level (editor only)."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		const FName Id = Args.Num() > 0 && !Args[0].Equals(TEXT("all"), ESearchCase::IgnoreCase) ? FName(*Args[0]) : NAME_None;
		const bool bRebuild = !(Args.Num() > 1 && Args[1].Equals(TEXT("keep"), ESearchCase::IgnoreCase));
		UPuffersIslandBuilder::BuildIslands(World, Id, bRebuild);
	}));
