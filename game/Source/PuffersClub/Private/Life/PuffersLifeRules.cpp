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
		// Night shifts: the whole day runs later. Kept positive so it only ever spills into later days.
		const int32 Shift = ((Resident.ShiftMinutes % FPuffersLifeRules::MinutesPerDay) + FPuffersLifeRules::MinutesPerDay) % FPuffersLifeRules::MinutesPerDay;
		Start += Shift;
		End += Shift;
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

EPuffersLifeActivity FPuffersLifeRules::DefaultActivityAt(int32 MinuteOfDay, int32 ShiftMinutes)
{
	const int32 M = (((MinuteOfDay - ShiftMinutes) % MinutesPerDay) + MinutesPerDay) % MinutesPerDay;
	return (M < 7 * 60 || M >= 23 * 60) ? EPuffersLifeActivity::Sleep : EPuffersLifeActivity::Home;
}

FPuffersLifePlan FPuffersLifeRules::BuildDay(const FPuffersResident& Resident, const FPuffersLifeArchetype& Archetype,
	const FPuffersLifeWorld& World, const FPuffersLifeSettings& Settings, int32 Day)
{
	using namespace PuffersLife;

	// 1. Paint each minute with the block that owns it. Earlier days first (only their part past midnight
	//    lands on today; a night shift plus a late block can reach two days on), then today, so today's later
	//    blocks win.
	struct FPaint { int32 Block = INDEX_NONE; int32 DayOffset = 0; };
	TArray<FPaint> Minutes;
	Minutes.SetNum(MinutesPerDay);

	for (int32 DayOffset = -2; DayOffset <= 0; ++DayOffset)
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
		const EPuffersLifeActivity DefaultAct = DefaultActivityAt(m, Resident.ShiftMinutes);
		int32 n = m + 1;
		while (n < MinutesPerDay && Minutes[n].Block == Key.Block && Minutes[n].DayOffset == Key.DayOffset
			&& (Key.Block != INDEX_NONE || DefaultActivityAt(n, Resident.ShiftMinutes) == DefaultAct))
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
	const TPair<FName, FName> Key(From, To);
	float Length = 0.f;
	if (const float* Cached = World.RouteLengthCache.Find(Key))
	{
		Length = *Cached;
	}
	else
	{
		TArray<FVector> Points;
		if (!FindRoute(World, From, To, Points))
		{
			return 0;
		}
		Length = FPuffersPolyline(Points).Length();
		World.RouteLengthCache.Add(Key, Length);
	}
	const float Meters = Length / 100.f;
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

// ---------------------------------------------------------------------------------------------------------
// Census: a million residents without holding them

void FPuffersLifeCensus::Build(const FPuffersLifeWorld& World, const TArray<FPuffersLifeArchetype>& Archetypes, const FPuffersLifeSettings& Settings)
{
	PoolCache.Reset();
	KindCache.Reset();
	Population = FMath::Max(0, Settings.Population);
	NeighborhoodRadius = Settings.NeighborhoodRadius;
	Homes = World.PlacesOfKind(EPuffersPlaceKind::Home);

	// Homes share the population by size (Capacity), so towers hold hundreds and houses a few.
	double Total = 0.0;
	for (const FName& Id : Homes)
	{
		Total += FMath::Max(1, World.Places[Id].Capacity);
	}
	HomeEnd.Reset(Homes.Num());
	double Running = 0.0;
	for (const FName& Id : Homes)
	{
		Running += FMath::Max(1, World.Places[Id].Capacity);
		HomeEnd.Add((int32)FMath::Min<double>(Population, FMath::FloorToDouble(Population * (Running / Total))));
	}
	if (HomeEnd.Num())
	{
		HomeEnd.Last() = Population;
	}

	ArchetypeEnd.Reset(Archetypes.Num());
	float Weight = 0.f;
	for (const FPuffersLifeArchetype& A : Archetypes)
	{
		Weight += FMath::Max(0.f, A.Weight);
		ArchetypeEnd.Add(Weight);
	}
}

int32 FPuffersLifeCensus::HomeIndexOf(int32 Resident) const
{
	return HomeEnd.Num() ? FMath::Clamp(Algo::UpperBound(HomeEnd, Resident), 0, HomeEnd.Num() - 1) : INDEX_NONE;
}

void FPuffersLifeCensus::HomeRange(int32 HomeIndex, int32& OutFirst, int32& OutEnd) const
{
	OutFirst = OutEnd = 0;
	if (HomeEnd.IsValidIndex(HomeIndex))
	{
		OutFirst = HomeIndex > 0 ? HomeEnd[HomeIndex - 1] : 0;
		OutEnd = HomeEnd[HomeIndex];
	}
}

int32 FPuffersLifeCensus::FindHome(FName Id) const
{
	const int32 Index = Algo::LowerBound(Homes, Id, [](const FName& A, const FName& B) { return A.LexicalLess(B); });
	return Homes.IsValidIndex(Index) && Homes[Index] == Id ? Index : INDEX_NONE;
}

const TArray<FName>& FPuffersLifeCensus::NearbyOfKind(const FPuffersLifeWorld& World, int32 HomeIndex, EPuffersPlaceKind Kind) const
{
	const int32 Key = HomeIndex * 256 + (int32)Kind;
	if (const TArray<FName>* Found = PoolCache.Find(Key))
	{
		return *Found;
	}
	const TArray<FName>* All = KindCache.Find((uint8)Kind);
	if (!All)
	{
		All = &KindCache.Add((uint8)Kind, World.PlacesOfKind(Kind));
	}
	TArray<FName> Options = *All;
	if (Homes.IsValidIndex(HomeIndex) && Options.Num() > 1)
	{
		const FVector Origin = World.Places[Homes[HomeIndex]].Location;
		Options.StableSort([&](const FName& L, const FName& R)
		{
			return FVector::DistSquared(World.Places[L].Location, Origin) < FVector::DistSquared(World.Places[R].Location, Origin);
		});
		int32 InRange = 0;
		while (InRange < Options.Num() && InRange < 16 && FVector::Dist(World.Places[Options[InRange]].Location, Origin) <= NeighborhoodRadius)
		{
			++InRange;
		}
		Options.SetNum(InRange > 0 ? InRange : FMath::Min(3, Options.Num()));
	}
	return PoolCache.Add(Key, MoveTemp(Options));
}

FPuffersLifeCensus FPuffersLifeCensus::CloneEmpty() const
{
	FPuffersLifeCensus Copy;
	Copy.Population = Population;
	Copy.Homes = Homes;
	Copy.HomeEnd = HomeEnd;
	Copy.ArchetypeEnd = ArchetypeEnd;
	Copy.NeighborhoodRadius = NeighborhoodRadius;
	return Copy;
}

TArrayView<const int32> FPuffersLifeVisitorIndex::At(FName Place) const
{
	const int32* Index = PlaceIndex.Find(Place);
	if (!Index || !Start.IsValidIndex(*Index + 1))
	{
		return TArrayView<const int32>();
	}
	return TArrayView<const int32>(Residents.GetData() + Start[*Index], Start[*Index + 1] - Start[*Index]);
}

FName FPuffersLifeRules::ResidentId(int32 Number)
{
	return *FString::Printf(TEXT("R_%07d"), Number);
}

int32 FPuffersLifeRules::ResidentNumber(FName Id)
{
	const FString S = Id.ToString();
	if (!S.StartsWith(TEXT("R_")) || S.Len() < 3)
	{
		return INDEX_NONE;
	}
	const FString Digits = S.RightChop(2);
	for (const TCHAR C : Digits)
	{
		if (!FChar::IsDigit(C))
		{
			return INDEX_NONE;
		}
	}
	const int64 Value = FCString::Atoi64(*Digits);
	return Value >= 0 && Value <= MAX_int32 ? (int32)Value : INDEX_NONE;
}

int32 FPuffersLifeRules::ArchetypeIndexFor(int32 Number, const FPuffersLifeSettings& Settings, const FPuffersLifeCensus& Census)
{
	if (!Census.IsValid())
	{
		return INDEX_NONE;
	}
	FRandomStream Stream(PuffersLife::Mix(Settings.Seed, Number, 17));
	const float Roll = Stream.FRand() * Census.ArchetypeEnd.Last();
	return FMath::Clamp(Algo::UpperBound(Census.ArchetypeEnd, Roll), 0, Census.ArchetypeEnd.Num() - 1);
}

FPuffersResident FPuffersLifeRules::MakeResident(int32 Number, const TArray<FPuffersLifeArchetype>& Archetypes,
	const FPuffersLifeWorld& World, const FPuffersLifeSettings& Settings, const FPuffersLifeCensus& Census,
	const TArray<FString>& FirstNames, const TArray<FString>& LastNames, bool bWithName)
{
	using namespace PuffersLife;
	FPuffersResident R;
	R.Id = ResidentId(Number);
	const int32 ArchIdx = ArchetypeIndexFor(Number, Settings, Census);
	if (!Archetypes.IsValidIndex(ArchIdx))
	{
		return R;
	}
	const FPuffersLifeArchetype& Arch = Archetypes[ArchIdx];
	R.Archetype = Arch.Id;

	FRandomStream Stream(Mix(Settings.Seed, Number, 29));
	R.Seed = Stream.RandHelper(MAX_int32);

	const int32 HomeIdx = Census.HomeIndexOf(Number);
	R.Home = Census.Homes.IsValidIndex(HomeIdx) ? Census.Homes[HomeIdx] : NAME_None;

	auto Pick = [&](EPuffersPlaceKind Kind) -> FName
	{
		const TArray<FName>& Pool = Census.NearbyOfKind(World, HomeIdx, Kind);
		return Pool.Num() ? Pool[Stream.RandHelper(Pool.Num())] : NAME_None;
	};

	// Workplaces never fill up. If the map has nowhere of the job's own kind yet, they work at a generic job
	// site, and failing that out on the street.
	if (Arch.WorkKind != EPuffersPlaceKind::Home && Arch.WorkKind != EPuffersPlaceKind::Street)
	{
		R.Work = Pick(Arch.WorkKind);
		if (R.Work.IsNone() && Arch.WorkKind != EPuffersPlaceKind::Work)
		{
			R.Work = Pick(EPuffersPlaceKind::Work);
		}
	}

	for (const FPuffersScheduleBlock& Block : Arch.Blocks)
	{
		if (Block.Place == EPuffersPlaceKind::Home || Block.Place == EPuffersPlaceKind::Work || R.Favorites.Contains(Block.Place))
		{
			continue;
		}
		const FName Fav = Pick(Block.Place);
		if (!Fav.IsNone())
		{
			R.Favorites.Add(Block.Place, Fav);
		}
	}

	// Title and shift.
	FString Title = Arch.Titles.Num() ? Arch.Titles[Stream.RandHelper(Arch.Titles.Num())] : Arch.JobTitle;
	if (Arch.Shifts.Num())
	{
		float Total = 0.f;
		for (const FPuffersJobShift& S : Arch.Shifts) { Total += FMath::Max(0.f, S.Weight); }
		float Roll = Stream.FRand() * Total;
		int32 Pick2 = 0;
		for (; Pick2 < Arch.Shifts.Num() - 1; ++Pick2)
		{
			Roll -= FMath::Max(0.f, Arch.Shifts[Pick2].Weight);
			if (Roll < 0.f) { break; }
		}
		const FPuffersJobShift& Shift = Arch.Shifts[Pick2];
		R.ShiftMinutes = ((FMath::RoundToInt(Shift.StartOffset * 60.f) % MinutesPerDay) + MinutesPerDay) % MinutesPerDay;
		if (!Shift.Name.IsEmpty())
		{
			Title = FString::Printf(TEXT("%s (%s shift)"), *Title, *Shift.Name);
		}
	}
	R.JobTitle = Title;

	if (bWithName)
	{
		R.Name = ResidentName(Number, Settings, FirstNames, LastNames);
	}
	return R;
}

FString FPuffersLifeRules::ResidentName(int32 Number, const FPuffersLifeSettings& Settings, const TArray<FString>& FirstNames, const TArray<FString>& LastNames)
{
	// Own stream so names can be searched without rolling the rest of the resident.
	FRandomStream Names(PuffersLife::Mix(Settings.Seed, Number, 41));
	const FString First = FirstNames.Num() ? FirstNames[Names.RandHelper(FirstNames.Num())] : TEXT("Resident");
	const FString Last = LastNames.Num() ? LastNames[Names.RandHelper(LastNames.Num())] : FString::FromInt(Number);
	return First + TEXT(" ") + Last;
}

FPuffersLifeVisitorIndex FPuffersLifeRules::BuildVisitorIndex(const TArray<FPuffersLifeArchetype>& Archetypes,
	const FPuffersLifeWorld& World, const FPuffersLifeSettings& Settings, const FPuffersLifeCensus& Census)
{
	FPuffersLifeVisitorIndex Out;
	TArray<FName> Order;
	World.Places.GetKeys(Order);
	Order.Sort([](const FName& A, const FName& B) { return A.LexicalLess(B); });
	for (int32 i = 0; i < Order.Num(); ++i)
	{
		Out.PlaceIndex.Add(Order[i], i);
	}

	// Two passes (count, then fill) so the only big allocation is the final list.
	TArray<int32> Counts;
	Counts.SetNumZeroed(Order.Num() + 1);
	const TArray<FString> NoNames;
	auto ForEachTie = [&](int32 Number, auto&& Fn)
	{
		const FPuffersResident R = MakeResident(Number, Archetypes, World, Settings, Census, NoNames, NoNames, false);
		TArray<int32, TInlineAllocator<8>> Seen;
		auto Add = [&](FName Place)
		{
			if (const int32* Index = Out.PlaceIndex.Find(Place); Index && !Seen.Contains(*Index))
			{
				Seen.Add(*Index);
				Fn(*Index);
			}
		};
		Add(R.Work);
		for (const TPair<EPuffersPlaceKind, FName>& Fav : R.Favorites)
		{
			Add(Fav.Value);
		}
	};
	for (int32 n = 0; n < Census.Population; ++n)
	{
		ForEachTie(n, [&](int32 Place) { ++Counts[Place]; });
	}
	Out.Start.SetNumZeroed(Order.Num() + 1);
	for (int32 i = 0; i < Order.Num(); ++i)
	{
		Out.Start[i + 1] = Out.Start[i] + Counts[i];
	}
	Out.Residents.SetNumUninitialized(Out.Start.Last());
	TArray<int32> Cursor = Out.Start;
	for (int32 n = 0; n < Census.Population; ++n)
	{
		ForEachTie(n, [&](int32 Place) { Out.Residents[Cursor[Place]++] = n; });
	}
	return Out;
}

int32 FPuffersLifeRules::CountJobs(const TArray<FPuffersLifeArchetype>& Archetypes)
{
	int32 Count = 0;
	for (const FPuffersLifeArchetype& A : Archetypes)
	{
		Count += FMath::Max(1, A.Titles.Num()) * FMath::Max(1, A.Shifts.Num());
	}
	return Count;
}

TArray<FPuffersResident> FPuffersLifeRules::GeneratePopulation(const TArray<FPuffersLifeArchetype>& Archetypes,
	const FPuffersLifeWorld& World, const FPuffersLifeSettings& Settings,
	const TArray<FString>& FirstNames, const TArray<FString>& LastNames)
{
	TArray<FPuffersResident> Out;
	FPuffersLifeCensus Census;
	Census.Build(World, Archetypes, Settings);
	if (!Census.IsValid())
	{
		return Out;
	}
	Out.Reserve(Census.Population);
	for (int32 i = 0; i < Census.Population; ++i)
	{
		Out.Add(MakeResident(i, Archetypes, World, Settings, Census, FirstNames, LastNames));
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
	for (int32 i = 0; i < Archetype.Shifts.Num(); ++i)
	{
		const FPuffersJobShift& Shift = Archetype.Shifts[i];
		if (Shift.StartOffset < 0.f || Shift.StartOffset > 24.f || Shift.Weight < 0.f)
		{
			Errors.Add(FString::Printf(TEXT("%s shift %d: offset must be 0-24 hours and weight 0 or more"), *Archetype.Id.ToString(), i));
		}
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
