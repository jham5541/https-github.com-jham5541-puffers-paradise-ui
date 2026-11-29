#include "World/PuffersIslandSubsystem.h"
#include "World/PuffersIslandRules.h"
#include "HAL/IConsoleManager.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Pawn.h"

void UPuffersIslandSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Reload();

	IConsoleManager& CM = IConsoleManager::Get();
	ConsoleCommands.Add(CM.RegisterConsoleCommand(TEXT("puffers.Islands.Info"), TEXT("Islands and lot counts"),
		FConsoleCommandDelegate::CreateWeakLambda(this, [this]()
		{
			for (const FPuffersIsland& I : Data.Islands)
			{
				UE_LOG(LogPuffersIslands, Display, TEXT("%-12s %-16s %5.2f km2  %4d lots  %s  peak %.0f m"),
					*I.Id.ToString(), *I.Name, I.AreaKm2, I.LotCount, *I.CountyId.ToString(), I.PeakM);
			}
			UE_LOG(LogPuffersIslands, Display, TEXT("%d islands, %d lots, %d bridges, %d ferries"), Data.Islands.Num(), Data.Lots.Num(), Data.Bridges.Num(), Data.Ferries.Num());
		})));
	ConsoleCommands.Add(CM.RegisterConsoleCommand(TEXT("puffers.Islands.Here"), TEXT("Island and lot under the player"),
		FConsoleCommandDelegate::CreateWeakLambda(this, [this]()
		{
			const UWorld* World = GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr;
			const APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
			const APawn* Pawn = PC ? PC->GetPawn() : nullptr;
			if (!Pawn)
			{
				UE_LOG(LogPuffersIslands, Display, TEXT("No player pawn"));
				return;
			}
			FPuffersIsland Island;
			FPuffersIslandLot Lot;
			const bool bIsland = GetIslandAt(Pawn->GetActorLocation(), Island);
			const bool bLot = GetLotAt(Pawn->GetActorLocation(), Lot);
			UE_LOG(LogPuffersIslands, Display, TEXT("Island: %s  Lot: %s %s"), bIsland ? *Island.Name : TEXT("none"),
				bLot ? *Lot.LotId.ToString() : TEXT("none"), bLot ? *FString::Printf(TEXT("(%d cells, $%d)"), Lot.Cells, Lot.Price) : TEXT(""));
		})));
	ConsoleCommands.Add(CM.RegisterConsoleCommand(TEXT("puffers.Islands.Validate"), TEXT("Check island lot data"),
		FConsoleCommandDelegate::CreateWeakLambda(this, [this]()
		{
			const TArray<FString> Problems = FPuffersIslandRules::Validate(Data);
			for (const FString& P : Problems)
			{
				UE_LOG(LogPuffersIslands, Warning, TEXT("%s"), *P);
			}
			UE_LOG(LogPuffersIslands, Display, TEXT("Island data: %d problems in %d lots"), Problems.Num(), Data.Lots.Num());
		})));
}

void UPuffersIslandSubsystem::Deinitialize()
{
	for (IConsoleObject* C : ConsoleCommands)
	{
		IConsoleManager::Get().UnregisterConsoleObject(C);
	}
	ConsoleCommands.Reset();
	Super::Deinitialize();
}

bool UPuffersIslandSubsystem::Reload()
{
	FString Error;
	Data = FPuffersIslandDataSet();
	if (!FPuffersIslandRules::LoadFromContent(Data, Error))
	{
		UE_LOG(LogPuffersIslands, Warning, TEXT("Islands not loaded: %s"), *Error);
		return false;
	}
	UE_LOG(LogPuffersIslands, Log, TEXT("Islands: %d islands, %d lots"), Data.Islands.Num(), Data.Lots.Num());
	return true;
}

bool UPuffersIslandSubsystem::GetIslandAt(const FVector& WorldLocation, FPuffersIsland& OutIsland) const
{
	const int32 Index = FPuffersIslandRules::FindIslandAt(Data, FPuffersIslandRules::WorldToMap(WorldLocation, Data.WorldOriginMapM));
	if (Index == INDEX_NONE)
	{
		return false;
	}
	OutIsland = Data.Islands[Index];
	return true;
}

bool UPuffersIslandSubsystem::GetLotAt(const FVector& WorldLocation, FPuffersIslandLot& OutLot) const
{
	const FPuffersIslandLot* Lot = FPuffersIslandRules::FindLotAt(Data, FPuffersIslandRules::WorldToMap(WorldLocation, Data.WorldOriginMapM));
	if (!Lot)
	{
		return false;
	}
	OutLot = *Lot;
	return true;
}

bool UPuffersIslandSubsystem::GetLot(FName LotId, FPuffersIslandLot& OutLot) const
{
	const FPuffersIslandLot* Lot = FPuffersIslandRules::FindLot(Data, LotId);
	if (!Lot)
	{
		return false;
	}
	OutLot = *Lot;
	return true;
}

TArray<FPuffersIslandLot> UPuffersIslandSubsystem::GetLotsOnIsland(FName IslandId) const
{
	return Data.Lots.FilterByPredicate([IslandId](const FPuffersIslandLot& L) { return L.IslandId == IslandId; });
}

FVector UPuffersIslandSubsystem::GetLotCenterWorld(FName LotId) const
{
	const FPuffersIslandLot* Lot = FPuffersIslandRules::FindLot(Data, LotId);
	return Lot ? FPuffersIslandRules::MapToWorld(Lot->GetBoundsMapM(Data.CellM).GetCenter(), Data.WorldOriginMapM) : FVector::ZeroVector;
}

bool UPuffersIslandSubsystem::IsFootprintOnLot(FName LotId, const FVector& WorldMin, const FVector& WorldMax) const
{
	const FVector2D A = FPuffersIslandRules::WorldToMap(WorldMin, Data.WorldOriginMapM);
	const FVector2D B = FPuffersIslandRules::WorldToMap(WorldMax, Data.WorldOriginMapM);
	return FPuffersIslandRules::IsFootprintOnLot(Data, LotId, FBox2D(FVector2D(FMath::Min(A.X, B.X), FMath::Min(A.Y, B.Y)), FVector2D(FMath::Max(A.X, B.X), FMath::Max(A.Y, B.Y))));
}

bool UPuffersIslandSubsystem::MakePlotListing(FName LotId, FPuffersPlotListing& OutListing) const
{
	const FPuffersIslandLot* Lot = FPuffersIslandRules::FindLot(Data, LotId);
	if (!Lot)
	{
		return false;
	}
	OutListing = FPuffersIslandRules::MakePlotListing(Data, *Lot);
	return true;
}

bool UPuffersIslandSubsystem::IsIslandLotId(FName PlotId)
{
	return PlotId.ToString().StartsWith(TEXT("ISL_"));
}
