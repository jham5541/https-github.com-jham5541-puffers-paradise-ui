#include "Life/PuffersLifeRules.h"
#include "Math/RandomStream.h"
#include "Algo/BinarySearch.h"
#include "Templates/TypeHash.h"

// ---------------------------------------------------------------------------------------------------------
// Polyline

void FPuffersPolyline::Set(const TArray<FVector>& InPoints)
{
	Points.Reset();
	Distances.Reset();
	for (const FVector& P : InPoints)
	{
		if (Points.Num() && FVector::DistSquared(Points.Last(), P) < 1.f)
		{
			continue; // drop duplicate points so directions stay defined
		}
		Distances.Add(Points.Num() ? Distances.Last() + FVector::Dist(Points.Last(), P) : 0.f);
		Points.Add(P);
	}
}

FVector FPuffersPolyline::LocationAt(float Distance) const
{
	if (Points.Num() == 0)
	{
		return FVector::ZeroVector;
	}
	if (Points.Num() == 1 || Distance <= 0.f)
	{
		return Points[0];
	}
	if (Distance >= Length())
	{
		return Points.Last();
	}
	// Binary search for the piece holding Distance.
	int32 Hi = Algo::UpperBound(Distances, Distance);
	Hi = FMath::Clamp(Hi, 1, Points.Num() - 1);
	const int32 Lo = Hi - 1;
	const float Piece = Distances[Hi] - Distances[Lo];
	const float Alpha = Piece > KINDA_SMALL_NUMBER ? (Distance - Distances[Lo]) / Piece : 0.f;
	return FMath::Lerp(Points[Lo], Points[Hi], Alpha);
}

FVector FPuffersPolyline::DirectionAt(float Distance) const
{
	if (Points.Num() < 2)
	{
		return FVector::ForwardVector;
	}
	int32 Hi = Algo::UpperBound(Distances, FMath::Clamp(Distance, 0.f, Length() - KINDA_SMALL_NUMBER));
	Hi = FMath::Clamp(Hi, 1, Points.Num() - 1);
	return (Points[Hi] - Points[Hi - 1]).GetSafeNormal();
}

float FPuffersPolyline::ClosestDistance(const FVector& Location) const
{
	if (Points.Num() < 2)
	{
		return 0.f;
	}
	float Best = 0.f;
	float BestDistSq = TNumericLimits<float>::Max();
	for (int32 i = 1; i < Points.Num(); ++i)
	{
		const FVector Closest = FMath::ClosestPointOnSegment(Location, Points[i - 1], Points[i]);
		const float DistSq = FVector::DistSquared(Closest, Location);
		if (DistSq < BestDistSq)
		{
			BestDistSq = DistSq;
			Best = Distances[i - 1] + FVector::Dist(Points[i - 1], Closest);
		}
	}
	return Best;
}

// ---------------------------------------------------------------------------------------------------------
// World

TArray<FName> FPuffersLifeWorld::PlacesOfKind(EPuffersPlaceKind Kind) const
{
	TArray<FName> Out;
	for (const TPair<FName, FPuffersLifePlace>& Pair : Places)
	{
		if (Pair.Value.Kind == Kind)
		{
			Out.Add(Pair.Key);
		}
	}
	// Level actors can be gathered in any order; sort so generation stays deterministic.
	Out.Sort([](const FName& A, const FName& B) { return A.LexicalLess(B); });
	return Out;
}

// ---------------------------------------------------------------------------------------------------------
// Rules

namespace PuffersLife
{
	struct FBlockInstance
	{
		bool bRuns = false;
		int32 Start = 0; // minutes from that day's midnight
		int32 End = 0;   // may pass 1440
	};

	int32 Mix(int32 A, int32 B, int32 C = 0)
	{
		return (int32)HashCombine(HashCombine(GetTypeHash(A), GetTypeHash(B)), GetTypeHash(C));
	}

	// The same block on the same day always rolls the same way, whichever day's plan asks.
	FBlockInstance Roll(const FPuffersResident& Resident, const FPuffersLifeArchetype& Archetype, int32 BlockIndex, int32 Day)
	{
		const FPuffersScheduleBlock& Block = Archetype.Blocks[BlockIndex];
		FBlockInstance Out;
		if (!FPuffersLifeRules::BlockRunsOn(Block, Day))
		{
			return Out;
		}
		FRandomStream Stream(Mix(Resident.Seed, Day, BlockIndex + 1));
		if (Stream.FRand() > Block.Chance)
		{
			return Out;
		}
		const int32 Var = FMath::Max(0, Archetype.VarianceMinutes);
		int32 Start = FMath::RoundToInt(FMath::Clamp(Block.Start, 0.f, 24.f) * 60.f) + (Var ? Stream.RandRange(-Var, Var) : 0);
		int32 End = FMath::RoundToInt(FMath::Clamp(Block.End, 0.f, 24.f) * 60.f) + (Var ? Stream.RandRange(-Var, Var) : 0);
		if (Block.End <= Block.Start)
		{
			End += FPuffersLifeRules::MinutesPerDay; // runs past midnight
		}
		if (End <= Start)
		{
			End = Start + 1;
		}
		Out.bRuns = true;
		Out.Start = Start;
		Out.End = End;
		return Out;
	}

	FName PickPlace(const FPuffersResident& Resident, EPuffersPlaceKind Kind, const FPuffersLifeWorld& World, int32 Day, int32 Salt)
	{
		switch (Kind)
		{
		case EPuffersPlaceKind::Home:
			return Resident.Home;
		case EPuffersPlaceKind::Work:
			if (!Resident.Work.IsNone())
			{
				return Resident.Work;
			}
			break;
		default:
			break;
		}
		if (const FName* Favorite = Resident.Favorites.Find(Kind))
		{
			if (World.Places.Contains(*Favorite))
			{
				return *Favorite;
			}
		}
		const TArray<FName> Options = World.PlacesOfKind(Kind);
		if (Options.Num())
		{
			FRandomStream Stream(Mix(Resident.Seed, Day, Salt + 7919));
			return Options[Stream.RandHelper(Options.Num())];
		}
		return Resident.Home;
	}

	FVector SpreadOffset(int32 Spread, int32 Salt, float Radius)
	{
		FRandomStream Stream(Mix(Spread, Salt, 31));
		const float Angle = Stream.FRandRange(0.f, 2.f * PI);
		const float Dist = FMath::Sqrt(Stream.FRand()) * Radius * 0.8f;
		return FVector(FMath::Cos(Angle) * Dist, FMath::Sin(Angle) * Dist, 0.f);
	}
}

bool FPuffersLifeRules::IsWeekend(int32 Day)
{
	const int32 WeekDay = ((Day % 7) + 7) % 7;
	return WeekDay >= 5;
}

bool FPuffersLifeRules::BlockRunsOn(const FPuffersScheduleBlock& Block, int32 Day)
{
	switch (Block.Days)
	{
	case EPuffersLifeDays::Weekday: return !IsWeekend(Day);
	case EPuffersLifeDays::Weekend: return IsWeekend(Day);
	default: return true;
	}
}

EPuffersLifeActivity FPuffersLifeRules::DefaultActivityAt(int32 MinuteOfDay)
{
	return (MinuteOfDay < 7 * 60 || MinuteOfDay >= 23 * 60) ? EPuffersLifeActivity::Sleep : EPuffersLifeActivity::Home;
}

FPuffersLifePlan FPuffersLifeRules::BuildDay(const FPuffersResident& Resident, const FPuffersLifeArchetype& Archetype,
	const FPuffersLifeWorld& World, const FPuffersLifeSettings& Settings, int32 Day)
{
	using namespace PuffersLife;

	// 1. Paint each minute with the block that owns it. Yesterday first (only its part past midnight
	//    lands on today), then today, so today's later blocks win.
	struct FPaint { int32 Block = INDEX_NONE; int32 DayOffset = 0; };
	TArray<FPaint> Minutes;
	Minutes.SetNum(MinutesPerDay);

	for (int32 DayOffset = -1; DayOffset <= 0; ++DayOffset)
	{
		for (int32 b = 0; b < Archetype.Blocks.Num(); ++b)
		{
			const FBlockInstance Inst = Roll(Resident, Archetype, b, Day + DayOffset);
			if (!Inst.bRuns)
			{
				continue;
			}
			const int32 From = FMath::Clamp(Inst.Start + DayOffset * MinutesPerDay, 0, MinutesPerDay);
			const int32 To = FMath::Clamp(Inst.End + DayOffset * MinutesPerDay, 0, MinutesPerDay);
			for (int32 m = From; m < To; ++m)
			{
				Minutes[m].Block = b;
				Minutes[m].DayOffset = DayOffset;
			}
		}
	}

	// 2. Collapse into stretches and resolve each to a real place.
	FPuffersLifePlan Plan;
	Plan.Resident = Resident.Id;
	Plan.Day = Day;
	for (int32 m = 0; m < MinutesPerDay;)
	{
		const FPaint Key = Minutes[m];
		const EPuffersLifeActivity DefaultAct = DefaultActivityAt(m);
		int32 n = m + 1;
		while (n < MinutesPerDay && Minutes[n].Block == Key.Block && Minutes[n].DayOffset == Key.DayOffset
			&& (Key.Block != INDEX_NONE || DefaultActivityAt(n) == DefaultAct))
		{
			++n;
		}

		FPuffersLifeMoment Moment;
		Moment.Start = m;
		Moment.End = n;
		if (Key.Block == INDEX_NONE)
		{
			Moment.Activity = DefaultAct;
			Moment.Place = Resident.Home;
		}
		else
		{
			const FPuffersScheduleBlock& Block = Archetype.Blocks[Key.Block];
			Moment.Activity = Block.Activity;
			// Salt by block and the day it started on, so a night out that runs past midnight stays at one bar.
			Moment.Place = PickPlace(Resident, Block.Place, World, Day + Key.DayOffset, Key.Block * 13 + 1);
		}

		// Merge with the previous stretch when nothing actually changes.
		if (Plan.Moments.Num() && Plan.Moments.Last().Activity == Moment.Activity && Plan.Moments.Last().Place == Moment.Place)
		{
			Plan.Moments.Last().End = Moment.End;
		}
		else
		{
			Plan.Moments.Add(Moment);
		}
		m = n;
	}

	// 3. Insert commutes wherever the place changes. Travel time comes out of the end of the stretch
	//    before (leave early), then the start of the stretch after (arrive late), keeping MinStay in each.
	TArray<FPuffersLifeMoment> WithTravel;
	WithTravel.Reserve(Plan.Moments.Num() * 2);
	for (int32 i = 0; i < Plan.Moments.Num(); ++i)
	{
		FPuffersLifeMoment Current = Plan.Moments[i];
		if (WithTravel.Num())
		{
			FPuffersLifeMoment& Prev = WithTravel.Last();
			if (Prev.Place != Current.Place)
			{
				const int32 Travel = TravelMinutes(World, Settings, Prev.Place, Current.Place);
				const int32 MinStay = FMath::Max(1, Settings.MinStayMinutes);
				const int32 FromPrev = FMath::Min(Travel, FMath::Max(0, (Prev.End - Prev.Start) - MinStay));
				const int32 FromNext = FMath::Min(Travel - FromPrev, FMath::Max(0, (Current.End - Current.Start) - MinStay));
				if (FromPrev + FromNext > 0)
				{
					FPuffersLifeMoment Commute;
					Commute.Activity = EPuffersLifeActivity::Commute;
					Commute.From = Prev.Place;
					Commute.Place = Current.Place;
					Commute.Start = Prev.End - FromPrev;
					Commute.End = Current.Start + FromNext;
					Prev.End = Commute.Start;
					Current.Start = Commute.End;
					if (Prev.End <= Prev.Start)
					{
						WithTravel.Pop();
					}
					WithTravel.Add(Commute);
				}
			}
		}
		if (Current.End > Current.Start)
		{
			WithTravel.Add(Current);
		}
	}
	Plan.Moments = MoveTemp(WithTravel);
	return Plan;
}

int32 FPuffersLifeRules::MomentIndexAt(const FPuffersLifePlan& Plan, int32 MinuteOfDay)
{
	for (int32 i = 0; i < Plan.Moments.Num(); ++i)
	{
		if (MinuteOfDay >= Plan.Moments[i].Start && MinuteOfDay < Plan.Moments[i].End)
		{
			return i;
		}
	}
	return INDEX_NONE;
}

bool FPuffersLifeRules::FindRoute(const FPuffersLifeWorld& World, FName From, FName To, TArray<FVector>& OutPoints)
{
	OutPoints.Reset();
	const FPuffersLifePlace* A = World.FindPlace(From);
	const FPuffersLifePlace* B = World.FindPlace(To);
	if (!A || !B)
	{
		return false;
	}
	if (From == To)
	{
		OutPoints = { A->Location, B->Location };
		return true;
	}

	// Dijkstra over the path network. Edge = one route, walked forwards or (if two-way) backwards.
	struct FEdge { FName To; int32 Route; bool bReverse; float Length; };
	TMap<FName, TArray<FEdge>> Graph;
	for (int32 r = 0; r < World.Routes.Num(); ++r)
	{
		const FPuffersLifeRoute& Route = World.Routes[r];
		const float Len = FPuffersPolyline(Route.Points).Length();
		Graph.FindOrAdd(Route.From).Add({ Route.To, r, false, Len });
		if (Route.bTwoWay)
		{
			Graph.FindOrAdd(Route.To).Add({ Route.From, r, true, Len });
		}
	}

	TMap<FName, float> Best;
	TMap<FName, FEdge> CameBy;
	TMap<FName, FName> Parent;
	TArray<TPair<float, FName>> Open;
	Best.Add(From, 0.f);
	Open.Add({ 0.f, From });
	bool bFound = false;
	while (Open.Num())
	{
		int32 BestIdx = 0;
		for (int32 i = 1; i < Open.Num(); ++i)
		{
			if (Open[i].Key < Open[BestIdx].Key) { BestIdx = i; }
		}
		const TPair<float, FName> Node = Open[BestIdx];
		Open.RemoveAtSwap(BestIdx);
		if (Node.Value == To)
		{
			bFound = true;
			break;
		}
		if (Node.Key > Best.FindRef(Node.Value) + KINDA_SMALL_NUMBER)
		{
			continue;
		}
		if (const TArray<FEdge>* Edges = Graph.Find(Node.Value))
		{
			for (const FEdge& Edge : *Edges)
			{
				const float Cost = Node.Key + Edge.Length;
				const float* Known = Best.Find(Edge.To);
				if (!Known || Cost < *Known)
				{
					Best.Add(Edge.To, Cost);
					CameBy.Add(Edge.To, Edge);
					Parent.Add(Edge.To, Node.Value);
					Open.Add({ Cost, Edge.To });
				}
			}
		}
	}

	OutPoints.Add(A->Location);
	if (bFound)
	{
		TArray<FEdge> Chain;
		for (FName Node = To; Node != From; Node = Parent.FindChecked(Node))
		{
			Chain.Insert(CameBy.FindChecked(Node), 0);
		}
		for (const FEdge& Edge : Chain)
		{
			const TArray<FVector>& Pts = World.Routes[Edge.Route].Points;
			for (int32 i = 0; i < Pts.Num(); ++i)
			{
				OutPoints.Add(Pts[Edge.bReverse ? Pts.Num() - 1 - i : i]);
			}
		}
	}
	OutPoints.Add(B->Location);
	return true;
}

int32 FPuffersLifeRules::TravelMinutes(const FPuffersLifeWorld& World, const FPuffersLifeSettings& Settings, FName From, FName To)
{
	if (From == To)
	{
		return 0;
	}
	TArray<FVector> Points;
	if (!FindRoute(World, From, To, Points))
	{
		return 0;
	}
	const float Meters = FPuffersPolyline(Points).Length() / 100.f;
	return FMath::Max(1, FMath::CeilToInt(Meters / FMath::Max(1.f, Settings.TravelMetersPerMinute)));
}

FVector FPuffersLifeRules::AbstractLocation(const FPuffersLifePlan& Plan, const FPuffersLifeWorld& World, double MinuteOfDay, int32 Spread)
{
	const int32 Index = MomentIndexAt(Plan, FMath::FloorToInt(MinuteOfDay));
	if (Index == INDEX_NONE)
	{
		return FVector::ZeroVector;
	}
	const FPuffersLifeMoment& Moment = Plan.Moments[Index];
	if (Moment.Activity == EPuffersLifeActivity::Commute)
	{
		TArray<FVector> Points;
		FindRoute(World, Moment.From, Moment.Place, Points);
		const FPuffersPolyline Line(Points);
		const double Alpha = FMath::Clamp((MinuteOfDay - Moment.Start) / FMath::Max(1, Moment.End - Moment.Start), 0.0, 1.0);
		return Line.LocationAt((float)(Alpha * Line.Length()));
	}
	if (const FPuffersLifePlace* Place = World.FindPlace(Moment.Place))
	{
		return Place->Location + PuffersLife::SpreadOffset(Spread, Moment.Start, Place->Radius);
	}
	return FVector::ZeroVector;
}

TArray<FPuffersResident> FPuffersLifeRules::GeneratePopulation(const TArray<FPuffersLifeArchetype>& Archetypes,
	const FPuffersLifeWorld& World, const FPuffersLifeSettings& Settings,
	const TArray<FString>& FirstNames, const TArray<FString>& LastNames)
{
	TArray<FPuffersResident> Out;
	const TArray<FName> Homes = World.PlacesOfKind(EPuffersPlaceKind::Home);
	float TotalWeight = 0.f;
	for (const FPuffersLifeArchetype& A : Archetypes)
	{
		TotalWeight += FMath::Max(0.f, A.Weight);
	}
	if (Homes.Num() == 0 || TotalWeight <= 0.f)
	{
		return Out;
	}

	FRandomStream Stream(Settings.Seed);
	TMap<FName, int32> Occupancy;

	auto HasRoom = [&](FName Id)
	{
		const FPuffersLifePlace* Place = World.FindPlace(Id);
		return !Place || Place->Capacity <= 0 || Occupancy.FindRef(Id) < Place->Capacity;
	};

	// Nearby places first; pick randomly among those inside the neighbourhood, else among the closest 3.
	auto PickNear = [&](EPuffersPlaceKind Kind, const FVector& Origin, bool bRespectCapacity) -> FName
	{
		TArray<FName> Options = World.PlacesOfKind(Kind);
		if (bRespectCapacity)
		{
			Options.RemoveAll([&](const FName& Id) { return !HasRoom(Id); });
		}
		if (Options.Num() == 0)
		{
			return NAME_None;
		}
		Options.StableSort([&](const FName& L, const FName& R)
		{
			return FVector::DistSquared(World.Places[L].Location, Origin) < FVector::DistSquared(World.Places[R].Location, Origin);
		});
		int32 InRange = 0;
		while (InRange < Options.Num() && FVector::Dist(World.Places[Options[InRange]].Location, Origin) <= Settings.NeighborhoodRadius)
		{
			++InRange;
		}
		const int32 Pool = InRange > 0 ? InRange : FMath::Min(3, Options.Num());
		return Options[Stream.RandHelper(Pool)];
	};

	for (int32 i = 0; i < Settings.Population; ++i)
	{
		// Archetype by weight.
		float Roll = Stream.FRand() * TotalWeight;
		int32 ArchIdx = 0;
		for (; ArchIdx < Archetypes.Num() - 1; ++ArchIdx)
		{
			Roll -= FMath::Max(0.f, Archetypes[ArchIdx].Weight);
			if (Roll < 0.f) { break; }
		}
		const FPuffersLifeArchetype& Arch = Archetypes[ArchIdx];

		FPuffersResident R;
		R.Id = *FString::Printf(TEXT("R_%04d"), i);
		R.Archetype = Arch.Id;
		R.Seed = Stream.RandHelper(MAX_int32);

		// Home: random with room, else any.
		FName Home = NAME_None;
		for (int32 Try = 0; Try < 8 && Home.IsNone(); ++Try)
		{
			const FName Candidate = Homes[Stream.RandHelper(Homes.Num())];
			if (HasRoom(Candidate)) { Home = Candidate; }
		}
		R.Home = Home.IsNone() ? Homes[Stream.RandHelper(Homes.Num())] : Home;
		Occupancy.FindOrAdd(R.Home)++;
		const FVector HomeLoc = World.Places[R.Home].Location;

		if (Arch.WorkKind != EPuffersPlaceKind::Home && Arch.WorkKind != EPuffersPlaceKind::Street)
		{
			R.Work = PickNear(Arch.WorkKind, HomeLoc, true);
			if (R.Work.IsNone()) { R.Work = PickNear(Arch.WorkKind, HomeLoc, false); }
			if (!R.Work.IsNone()) { Occupancy.FindOrAdd(R.Work)++; }
		}

		for (const FPuffersScheduleBlock& Block : Arch.Blocks)
		{
			if (Block.Place == EPuffersPlaceKind::Home || Block.Place == EPuffersPlaceKind::Work || R.Favorites.Contains(Block.Place))
			{
				continue;
			}
			const FName Fav = PickNear(Block.Place, HomeLoc, false);
			if (!Fav.IsNone()) { R.Favorites.Add(Block.Place, Fav); }
		}

		const FString First = FirstNames.Num() ? FirstNames[Stream.RandHelper(FirstNames.Num())] : TEXT("Resident");
		const FString Last = LastNames.Num() ? LastNames[Stream.RandHelper(LastNames.Num())] : FString::FromInt(i);
		R.Name = First + TEXT(" ") + Last;
		Out.Add(R);
	}
	return Out;
}

TArray<FString> FPuffersLifeRules::Validate(const FPuffersLifeArchetype& Archetype)
{
	TArray<FString> Errors;
	if (Archetype.Id.IsNone())
	{
		Errors.Add(TEXT("Archetype has no Id"));
	}
	if (Archetype.Blocks.Num() == 0)
	{
		Errors.Add(FString::Printf(TEXT("%s has no schedule blocks"), *Archetype.Id.ToString()));
	}
	TSet<FString> Seen;
	for (int32 i = 0; i < Archetype.Blocks.Num(); ++i)
	{
		const FPuffersScheduleBlock& B = Archetype.Blocks[i];
		if (B.Start < 0.f || B.Start > 24.f || B.End < 0.f || B.End > 24.f)
		{
			Errors.Add(FString::Printf(TEXT("%s block %d: hours must be 0-24"), *Archetype.Id.ToString(), i));
		}
		if (FMath::IsNearlyEqual(B.Start, B.End))
		{
			Errors.Add(FString::Printf(TEXT("%s block %d: starts and ends at the same hour"), *Archetype.Id.ToString(), i));
		}
		if (B.Chance < 0.f || B.Chance > 1.f)
		{
			Errors.Add(FString::Printf(TEXT("%s block %d: chance must be 0-1"), *Archetype.Id.ToString(), i));
		}
		if (B.Activity == EPuffersLifeActivity::Commute)
		{
			Errors.Add(FString::Printf(TEXT("%s block %d: Commute is added automatically, don't schedule it"), *Archetype.Id.ToString(), i));
		}
		const FString Key = FString::Printf(TEXT("%.2f-%.2f-%d"), B.Start, B.End, (int32)B.Days);
		if (Seen.Contains(Key))
		{
			Errors.Add(FString::Printf(TEXT("%s block %d: same hours and days as an earlier block"), *Archetype.Id.ToString(), i));
		}
		Seen.Add(Key);
	}
	return Errors;
}

FString FPuffersLifeRules::FormatMinute(int32 MinuteOfDay)
{
	const int32 M = ((MinuteOfDay % MinutesPerDay) + MinutesPerDay) % MinutesPerDay;
	return FString::Printf(TEXT("%02d:%02d"), M / 60, M % 60);
}

FString FPuffersLifeRules::ActivityName(EPuffersLifeActivity Activity)
{
	return StaticEnum<EPuffersLifeActivity>()->GetNameStringByValue((int64)Activity);
}

FString FPuffersLifeRules::PlaceKindName(EPuffersPlaceKind Kind)
{
	return StaticEnum<EPuffersPlaceKind>()->GetNameStringByValue((int64)Kind);
}

TArray<FName> FPuffersLifeRules::ClipCandidates(EPuffersLifeActivity Activity, EPuffersPlaceKind PlaceKind)
{
	const FString Act = ActivityName(Activity);
	return {
		*FString::Printf(TEXT("Activity_%s_%s"), *Act, *PlaceKindName(PlaceKind)),
		*FString::Printf(TEXT("Activity_%s"), *Act),
		TEXT("Idle")
	};
}
