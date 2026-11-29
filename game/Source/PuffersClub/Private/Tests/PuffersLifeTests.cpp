// NPC daily lives rules. Run with the other Puffers tests: Automation RunTests Puffers.Life

#include "Misc/AutomationTest.h"
#include "Life/PuffersLifeRules.h"
#include "Cinematics/PuffersRailShot.h"
#include "Life/PuffersResidentTalk.h"
#include "HAL/FileManager.h"
#include "JsonObjectConverter.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace PuffersLifeTests
{
	FPuffersLifePlace Place(const TCHAR* Id, EPuffersPlaceKind Kind, FVector Loc)
	{
		FPuffersLifePlace P;
		P.Id = Id;
		P.Kind = Kind;
		P.Location = Loc;
		return P;
	}

	FPuffersLifeWorld MakeWorld()
	{
		FPuffersLifeWorld W;
		for (const FPuffersLifePlace& P : {
			Place(TEXT("Home"), EPuffersPlaceKind::Home, FVector(0, 0, 0)),
			Place(TEXT("Office"), EPuffersPlaceKind::Work, FVector(80000, 0, 0)),   // 800 m
			Place(TEXT("Cafe"), EPuffersPlaceKind::Food, FVector(80000, 8000, 0)),
			Place(TEXT("Bar"), EPuffersPlaceKind::Bar, FVector(0, 40000, 0)),
			Place(TEXT("Corner"), EPuffersPlaceKind::Street, FVector(40000, 0, 0)) })
		{
			W.Places.Add(P.Id, P);
		}
		return W;
	}

	FPuffersLifeArchetype OfficeArchetype()
	{
		FPuffersLifeArchetype A;
		A.Id = TEXT("Office");
		A.WorkKind = EPuffersPlaceKind::Work;
		A.VarianceMinutes = 0;
		FPuffersScheduleBlock Work;
		Work.Start = 9; Work.End = 17; Work.Activity = EPuffersLifeActivity::Work; Work.Place = EPuffersPlaceKind::Work; Work.Days = EPuffersLifeDays::Weekday;
		FPuffersScheduleBlock Lunch;
		Lunch.Start = 12.5f; Lunch.End = 13.25f; Lunch.Activity = EPuffersLifeActivity::Eat; Lunch.Place = EPuffersPlaceKind::Food; Lunch.Days = EPuffersLifeDays::Weekday;
		FPuffersScheduleBlock Night;
		Night.Start = 22; Night.End = 2; Night.Activity = EPuffersLifeActivity::Party; Night.Place = EPuffersPlaceKind::Bar; Night.Days = EPuffersLifeDays::Weekend;
		A.Blocks = { Work, Lunch, Night };
		return A;
	}

	FPuffersResident Resident()
	{
		FPuffersResident R;
		R.Id = TEXT("R_0001");
		R.Archetype = TEXT("Office");
		R.Home = TEXT("Home");
		R.Work = TEXT("Office");
		R.Seed = 1234;
		return R;
	}

	bool Contiguous(const FPuffersLifePlan& Plan)
	{
		if (Plan.Moments.Num() == 0 || Plan.Moments[0].Start != 0 || Plan.Moments.Last().End != FPuffersLifeRules::MinutesPerDay)
		{
			return false;
		}
		for (int32 i = 1; i < Plan.Moments.Num(); ++i)
		{
			if (Plan.Moments[i].Start != Plan.Moments[i - 1].End || Plan.Moments[i].End <= Plan.Moments[i].Start)
			{
				return false;
			}
		}
		return true;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPuffersLifeWeekdayTest, "Puffers.Life.Plan.WeekdayCommuteWorkLunch",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPuffersLifeWeekdayTest::RunTest(const FString& Parameters)
{
	using namespace PuffersLifeTests;
	const FPuffersLifeWorld World = MakeWorld();
	FPuffersLifeSettings Settings;
	const FPuffersLifePlan Plan = FPuffersLifeRules::BuildDay(Resident(), OfficeArchetype(), World, Settings, 0); // Monday

	TestTrue(TEXT("Moments cover the whole day back to back"), Contiguous(Plan));
	TestTrue(TEXT("Asleep at 03:00"), Plan.Moments[FPuffersLifeRules::MomentIndexAt(Plan, 180)].Activity == EPuffersLifeActivity::Sleep);
	const FPuffersLifeMoment& Ten = Plan.Moments[FPuffersLifeRules::MomentIndexAt(Plan, 600)];
	TestTrue(TEXT("Working at 10:00"), Ten.Activity == EPuffersLifeActivity::Work);
	TestEqual(TEXT("At their own office"), Ten.Place, FName(TEXT("Office")));
	TestTrue(TEXT("Eating at 12:50"), Plan.Moments[FPuffersLifeRules::MomentIndexAt(Plan, 770)].Activity == EPuffersLifeActivity::Eat);

	// 800 m at 80 m/min = 10 minutes, taken out of the time at home before work.
	const int32 C = FPuffersLifeRules::MomentIndexAt(Plan, 9 * 60 - 5);
	TestTrue(TEXT("Commuting just before 09:00"), Plan.Moments[C].Activity == EPuffersLifeActivity::Commute);
	TestEqual(TEXT("Commute starts at home"), Plan.Moments[C].From, FName(TEXT("Home")));
	TestEqual(TEXT("Commute ends at the office"), Plan.Moments[C].Place, FName(TEXT("Office")));
	TestEqual(TEXT("Commute takes 10 minutes"), Plan.Moments[C].End - Plan.Moments[C].Start, 10);
	TestTrue(TEXT("Home at 20:00 on a Monday"), Plan.Moments[FPuffersLifeRules::MomentIndexAt(Plan, 1200)].Activity == EPuffersLifeActivity::Home);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPuffersLifeWeekendTest, "Puffers.Life.Plan.WeekendNightRunsPastMidnight",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPuffersLifeWeekendTest::RunTest(const FString& Parameters)
{
	using namespace PuffersLifeTests;
	const FPuffersLifeWorld World = MakeWorld();
	FPuffersLifeSettings Settings;
	const FPuffersLifePlan Sat = FPuffersLifeRules::BuildDay(Resident(), OfficeArchetype(), World, Settings, 5);
	const FPuffersLifePlan Sun = FPuffersLifeRules::BuildDay(Resident(), OfficeArchetype(), World, Settings, 6);
	const FPuffersLifePlan Mon = FPuffersLifeRules::BuildDay(Resident(), OfficeArchetype(), World, Settings, 7);

	TestTrue(TEXT("Saturday is the weekend"), FPuffersLifeRules::IsWeekend(5));
	TestFalse(TEXT("Next Monday is not"), FPuffersLifeRules::IsWeekend(7));
	TestTrue(TEXT("No work on Saturday"), Sat.Moments[FPuffersLifeRules::MomentIndexAt(Sat, 600)].Activity != EPuffersLifeActivity::Work);
	TestTrue(TEXT("Partying at 23:00 Saturday"), Sat.Moments[FPuffersLifeRules::MomentIndexAt(Sat, 23 * 60)].Activity == EPuffersLifeActivity::Party);
	TestTrue(TEXT("Saturday's night out is still going at 01:00 Sunday"), Sun.Moments[FPuffersLifeRules::MomentIndexAt(Sun, 60)].Activity == EPuffersLifeActivity::Party);
	TestTrue(TEXT("Sunday's night out spills into Monday too"), Mon.Moments[FPuffersLifeRules::MomentIndexAt(Mon, 60)].Activity == EPuffersLifeActivity::Party);
	TestTrue(TEXT("Monday still covers the day"), Contiguous(Mon));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPuffersLifeDeterminismTest, "Puffers.Life.Plan.SameSeedSameDay",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPuffersLifeDeterminismTest::RunTest(const FString& Parameters)
{
	using namespace PuffersLifeTests;
	const FPuffersLifeWorld World = MakeWorld();
	FPuffersLifeSettings Settings;
	FPuffersLifeArchetype Arch = OfficeArchetype();
	Arch.VarianceMinutes = 30;
	Arch.Blocks[2].Chance = 0.5f;

	const FPuffersLifePlan A = FPuffersLifeRules::BuildDay(Resident(), Arch, World, Settings, 3);
	const FPuffersLifePlan B = FPuffersLifeRules::BuildDay(Resident(), Arch, World, Settings, 3);
	TestEqual(TEXT("Same number of moments"), A.Moments.Num(), B.Moments.Num());
	bool bSame = A.Moments.Num() == B.Moments.Num();
	for (int32 i = 0; bSame && i < A.Moments.Num(); ++i)
	{
		bSame = A.Moments[i].Start == B.Moments[i].Start && A.Moments[i].Activity == B.Moments[i].Activity && A.Moments[i].Place == B.Moments[i].Place;
	}
	TestTrue(TEXT("Rebuilding a day gives the identical day (following someone stays consistent)"), bSame);

	// Variance means different weekdays start work at slightly different times.
	TSet<int32> WorkStarts;
	for (int32 Day = 0; Day < 5; ++Day)
	{
		const FPuffersLifePlan P = FPuffersLifeRules::BuildDay(Resident(), Arch, World, Settings, Day);
		for (const FPuffersLifeMoment& M : P.Moments)
		{
			if (M.Activity == EPuffersLifeActivity::Work) { WorkStarts.Add(M.Start); break; }
		}
	}
	TestTrue(TEXT("Work start varies across the week"), WorkStarts.Num() > 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPuffersLifeRouteTest, "Puffers.Life.Routes.ShortestPathOverNetwork",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPuffersLifeRouteTest::RunTest(const FString& Parameters)
{
	using namespace PuffersLifeTests;
	FPuffersLifeWorld World = MakeWorld();
	// Home -> Corner -> Office via two paths, with a kink in the first one.
	FPuffersLifeRoute A; A.From = TEXT("Home"); A.To = TEXT("Corner");
	A.Points = { FVector(0, 0, 0), FVector(20000, 5000, 0), FVector(40000, 0, 0) };
	FPuffersLifeRoute B; B.From = TEXT("Office"); B.To = TEXT("Corner"); // drawn the other way, two-way
	B.Points = { FVector(80000, 0, 0), FVector(40000, 0, 0) };
	World.Routes = { A, B };

	TArray<FVector> Points;
	TestTrue(TEXT("Route found"), FPuffersLifeRules::FindRoute(World, TEXT("Home"), TEXT("Office"), Points));
	TestTrue(TEXT("Route passes the kink"), Points.ContainsByPredicate([](const FVector& P) { return P.Equals(FVector(20000, 5000, 0)); }));
	TestTrue(TEXT("Route ends at the office"), Points.Last().Equals(FVector(80000, 0, 0)));
	const FPuffersPolyline Line(Points);
	TestTrue(TEXT("Second path walked backwards (two-way)"), Line.LocationAt(Line.Length() - 1.f).X > 79000.f);

	TArray<FVector> Straight;
	FPuffersLifeRules::FindRoute(World, TEXT("Home"), TEXT("Bar"), Straight);
	TestEqual(TEXT("No path to the bar: straight line"), Straight.Num(), 2);
	TestFalse(TEXT("Missing place fails"), FPuffersLifeRules::FindRoute(World, TEXT("Home"), TEXT("Nowhere"), Straight));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPuffersLifePolylineTest, "Puffers.Life.Routes.PolylineMeasures",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPuffersLifePolylineTest::RunTest(const FString& Parameters)
{
	const FPuffersPolyline Line({ FVector(0, 0, 0), FVector(100, 0, 0), FVector(100, 100, 0), FVector(100, 100, 0) });
	TestEqual(TEXT("Duplicate points dropped"), Line.Points.Num(), 3);
	TestEqual(TEXT("Length"), Line.Length(), 200.f);
	TestTrue(TEXT("Halfway is the corner"), Line.LocationAt(100.f).Equals(FVector(100, 0, 0)));
	TestTrue(TEXT("Direction on the second leg"), Line.DirectionAt(150.f).Equals(FVector(0, 1, 0)));
	TestEqual(TEXT("Closest distance to a point beside the second leg"), Line.ClosestDistance(FVector(150, 50, 0)), 150.f);
	TestTrue(TEXT("Past the end clamps"), Line.LocationAt(999.f).Equals(FVector(100, 100, 0)));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPuffersLifePopulationTest, "Puffers.Life.Population.HomesJobsFavourites",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPuffersLifePopulationTest::RunTest(const FString& Parameters)
{
	using namespace PuffersLifeTests;
	const FPuffersLifeWorld World = MakeWorld();
	FPuffersLifeSettings Settings;
	Settings.Population = 30;
	const TArray<FPuffersLifeArchetype> Archetypes = { OfficeArchetype() };
	const TArray<FPuffersResident> A = FPuffersLifeRules::GeneratePopulation(Archetypes, World, Settings, { TEXT("Dana") }, { TEXT("Reyes") });
	const TArray<FPuffersResident> B = FPuffersLifeRules::GeneratePopulation(Archetypes, World, Settings, { TEXT("Dana") }, { TEXT("Reyes") });

	TestEqual(TEXT("Population size"), A.Num(), 30);
	TestEqual(TEXT("Everyone lives at the only home"), A[7].Home, FName(TEXT("Home")));
	TestEqual(TEXT("Office archetype works at the office"), A[7].Work, FName(TEXT("Office")));
	TestEqual(TEXT("Favourite bar picked for the weekend block"), A[7].Favorites.FindRef(EPuffersPlaceKind::Bar), FName(TEXT("Bar")));
	TestEqual(TEXT("Same seed, same people"), A[12].Seed, B[12].Seed);
	TestEqual(TEXT("Names come from the lists"), A[0].Name, FString(TEXT("Dana Reyes")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPuffersLifeDataTest, "Puffers.Life.Data.LifeJsonIsValid",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPuffersLifeDataTest::RunTest(const FString& Parameters)
{
	FString Json;
	if (!TestTrue(TEXT("Life.json exists"), FFileHelper::LoadFileToString(Json, *(FPaths::ProjectContentDir() / TEXT("Data/Life/Life.json")))))
	{
		return false;
	}
	TSharedPtr<FJsonObject> Root;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
	if (!TestTrue(TEXT("Life.json parses"), FJsonSerializer::Deserialize(Reader, Root) && Root.IsValid()))
	{
		return false;
	}
	const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
	TArray<FPuffersLifeArchetype> Archetypes;
	if (Root->TryGetArrayField(TEXT("Archetypes"), Values))
	{
		FJsonObjectConverter::JsonArrayToUStruct(*Values, &Archetypes);
	}
	// Job files add more; there's no cap on how many.
	TArray<FString> JobFiles;
	const FString JobsDir = FPaths::ProjectContentDir() / TEXT("Data/Life/Jobs");
	IFileManager::Get().FindFiles(JobFiles, *(JobsDir / TEXT("*.json")), true, false);
	for (const FString& File : JobFiles)
	{
		FString JobJson;
		TSharedPtr<FJsonObject> JobRoot;
		TestTrue(*FString::Printf(TEXT("Jobs/%s loads"), *File), FFileHelper::LoadFileToString(JobJson, *(JobsDir / File)));
		const TSharedRef<TJsonReader<>> JobReader = TJsonReaderFactory<>::Create(JobJson);
		if (TestTrue(*FString::Printf(TEXT("Jobs/%s parses"), *File), FJsonSerializer::Deserialize(JobReader, JobRoot) && JobRoot.IsValid()))
		{
			const TArray<TSharedPtr<FJsonValue>>* JobValues = nullptr;
			TArray<FPuffersLifeArchetype> More;
			if (JobRoot->TryGetArrayField(TEXT("Archetypes"), JobValues))
			{
				FJsonObjectConverter::JsonArrayToUStruct(*JobValues, &More);
			}
			Archetypes.Append(More);
		}
	}
	TestTrue(TEXT("Has archetypes"), Archetypes.Num() >= 5);
	TestTrue(TEXT("Job catalog is big (titles x shifts)"), FPuffersLifeRules::CountJobs(Archetypes) >= 300);
	TSet<FName> Ids;
	for (const FPuffersLifeArchetype& Arch : Archetypes)
	{
		bool bDup = false;
		Ids.Add(Arch.Id, &bDup);
		TestFalse(*FString::Printf(TEXT("Job id %s is unique"), *Arch.Id.ToString()), bDup);
	}

	// Every archetype builds a full day for every day of the week in a world that has every kind of place.
	FPuffersLifeWorld World;
	const int32 KindCount = StaticEnum<EPuffersPlaceKind>()->NumEnums() - 1; // minus the generated _MAX
	for (int32 k = 0; k < KindCount; ++k)
	{
		FPuffersLifePlace P;
		P.Id = *FString::Printf(TEXT("P%d"), k);
		P.Kind = (EPuffersPlaceKind)k;
		P.Location = FVector(k * 20000.f, 0.f, 0.f);
		World.Places.Add(P.Id, P);
	}
	FPuffersLifeSettings Settings;
	Settings.Population = 50;
	const TArray<FPuffersResident> People = FPuffersLifeRules::GeneratePopulation(Archetypes, World, Settings, {}, {});
	TSet<FName> Used;
	for (const FPuffersResident& R : People)
	{
		Used.Add(R.Archetype);
	}
	for (const FPuffersLifeArchetype& Arch : Archetypes)
	{
		const TArray<FString> Problems = FPuffersLifeRules::Validate(Arch);
		TestEqual(*FString::Printf(TEXT("%s has no data problems: %s"), *Arch.Id.ToString(), *FString::Join(Problems, TEXT("; "))), Problems.Num(), 0);
		FPuffersResident R;
		R.Id = TEXT("T");
		R.Archetype = Arch.Id;
		R.Home = TEXT("P0");
		R.Work = Arch.WorkKind == EPuffersPlaceKind::Street ? NAME_None : *FString::Printf(TEXT("P%d"), (int32)Arch.WorkKind);
		R.Seed = 99;
		TArray<int32> ShiftMinutes = { 0 };
		for (const FPuffersJobShift& Shift : Arch.Shifts)
		{
			TestTrue(*FString::Printf(TEXT("%s shift offset is 0-24"), *Arch.Id.ToString()), Shift.StartOffset >= 0.f && Shift.StartOffset <= 24.f);
			ShiftMinutes.AddUnique(FMath::RoundToInt(Shift.StartOffset * 60.f) % FPuffersLifeRules::MinutesPerDay);
		}
		for (const int32 Shift : ShiftMinutes)
		{
			R.ShiftMinutes = Shift;
			for (int32 Day = 0; Day < 7; ++Day)
			{
				const FPuffersLifePlan Plan = FPuffersLifeRules::BuildDay(R, Arch, World, Settings, Day);
				TestTrue(*FString::Printf(TEXT("%s (shift +%d min) day %d covers 24 hours"), *Arch.Id.ToString(), Shift, Day), PuffersLifeTests::Contiguous(Plan));
			}
		}
	}
	TestTrue(TEXT("Population uses several archetypes"), Used.Num() >= 3);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPuffersRailShotTest, "Puffers.Life.Cinematics.RailEasing",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPuffersRailShotTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("Starts at the start"), APuffersRailShot::RailPosition(0.f, 4.f, 0.2f, 0.8f, true), 0.2f);
	TestEqual(TEXT("Ends at the end"), APuffersRailShot::RailPosition(4.f, 4.f, 0.2f, 0.8f, true), 0.8f);
	TestEqual(TEXT("Halfway is halfway either way"), APuffersRailShot::RailPosition(2.f, 4.f, 0.f, 1.f, true), 0.5f);
	TestTrue(TEXT("Easing starts slower than linear"), APuffersRailShot::RailPosition(0.4f, 4.f, 0.f, 1.f, true) < APuffersRailShot::RailPosition(0.4f, 4.f, 0.f, 1.f, false));
	TestEqual(TEXT("Past the end clamps"), APuffersRailShot::RailPosition(9.f, 4.f, 0.f, 1.f, false), 1.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPuffersLifeClipNamesTest, "Puffers.Life.Animation.ClipNames",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPuffersLifeClipNamesTest::RunTest(const FString& Parameters)
{
	const TArray<FName> Names = FPuffersLifeRules::ClipCandidates(EPuffersLifeActivity::Work, EPuffersPlaceKind::Food);
	TestEqual(TEXT("Most specific first"), Names[0], FName(TEXT("Activity_Work_Food")));
	TestEqual(TEXT("Then by activity"), Names[1], FName(TEXT("Activity_Work")));
	TestEqual(TEXT("Then idle"), Names[2], FName(TEXT("Idle")));
	TestEqual(TEXT("Clock text"), FPuffersLifeRules::FormatMinute(7 * 60 + 5), FString(TEXT("07:05")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPuffersLifeMillionTest, "Puffers.Life.Population.MillionOnDemand",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPuffersLifeMillionTest::RunTest(const FString& Parameters)
{
	using namespace PuffersLifeTests;
	FPuffersLifeWorld World = MakeWorld();
	FPuffersLifePlace Tower = Place(TEXT("Tower"), EPuffersPlaceKind::Home, FVector(1000, 0, 0));
	Tower.Capacity = 300;
	World.Places.Add(Tower.Id, Tower);
	World.Places[TEXT("Home")].Capacity = 100;
	FPuffersLifeSettings Settings;
	Settings.Population = 1000000;
	const TArray<FPuffersLifeArchetype> Archetypes = { OfficeArchetype() };
	FPuffersLifeCensus Census;
	Census.Build(World, Archetypes, Settings);

	TestTrue(TEXT("Census is valid"), Census.IsValid());
	TestEqual(TEXT("Two homes"), Census.Homes.Num(), 2);
	int32 First = 0, End = 0;
	Census.HomeRange(Census.FindHome(TEXT("Tower")), First, End);
	TestEqual(TEXT("The tower (3x the size) holds three quarters"), End - First, 750000);
	Census.HomeRange(Census.FindHome(TEXT("Home")), First, End);
	TestEqual(TEXT("Every resident has a home"), End - First + 750000, 1000000);

	const FPuffersResident Last = FPuffersLifeRules::MakeResident(999999, Archetypes, World, Settings, Census, { TEXT("Dana") }, { TEXT("Reyes") });
	const FPuffersResident Again = FPuffersLifeRules::MakeResident(999999, Archetypes, World, Settings, Census, { TEXT("Dana") }, { TEXT("Reyes") });
	TestEqual(TEXT("Resident one million has an id"), Last.Id, FName(TEXT("R_0999999")));
	TestEqual(TEXT("Id maps back to the number"), FPuffersLifeRules::ResidentNumber(Last.Id), 999999);
	TestEqual(TEXT("Not a generated id"), FPuffersLifeRules::ResidentNumber(TEXT("Saul")), (int32)INDEX_NONE);
	TestEqual(TEXT("Same number, same person"), Last.Seed, Again.Seed);
	TestEqual(TEXT("Last resident lives in the tower"), Last.Home, FName(TEXT("Tower")));
	TestEqual(TEXT("Works at the office"), Last.Work, FName(TEXT("Office")));
	TestEqual(TEXT("Name matches the cheap name roll"), Last.Name, FPuffersLifeRules::ResidentName(999999, Settings, { TEXT("Dana") }, { TEXT("Reyes") }));

	// Workplaces never fill up: everyone who works gets the office, however many there are.
	int32 AtOffice = 0;
	for (int32 n = 0; n < 2000; ++n)
	{
		AtOffice += FPuffersLifeRules::MakeResident(n * 499, Archetypes, World, Settings, Census, {}, {}, false).Work == TEXT("Office") ? 1 : 0;
	}
	TestEqual(TEXT("No job limit at a workplace"), AtOffice, 2000);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPuffersLifeJobsTest, "Puffers.Life.Jobs.TitlesShiftsAndFallback",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPuffersLifeJobsTest::RunTest(const FString& Parameters)
{
	using namespace PuffersLifeTests;
	const FPuffersLifeWorld World = MakeWorld(); // has no police station
	FPuffersLifeSettings Settings;
	Settings.Population = 500;

	FPuffersLifeArchetype Cop = OfficeArchetype();
	Cop.Id = TEXT("Cop");
	Cop.WorkKind = EPuffersPlaceKind::Police;
	Cop.Titles = { TEXT("Patrol Officer"), TEXT("Detective") };
	FPuffersJobShift Day;
	FPuffersJobShift Night;
	Night.Name = TEXT("Night");
	Night.StartOffset = 14.f;
	Cop.Shifts = { Day, Night };
	TestEqual(TEXT("2 titles x 2 shifts = 4 jobs"), FPuffersLifeRules::CountJobs({ Cop }), 4);

	const TArray<FPuffersResident> People = FPuffersLifeRules::GeneratePopulation({ Cop }, World, Settings, {}, {});
	int32 Nights = 0;
	bool bAllAtOffice = true;
	TSet<FString> Titles;
	for (const FPuffersResident& R : People)
	{
		bAllAtOffice &= R.Work == TEXT("Office");
		Titles.Add(R.JobTitle);
		if (R.ShiftMinutes == 14 * 60)
		{
			++Nights;
			TestTrue(TEXT("Night title says so"), R.JobTitle.EndsWith(TEXT("(Night shift)")));
		}
	}
	TestTrue(TEXT("No police station: they work at a generic job site"), bAllAtOffice);
	TestTrue(TEXT("Both shifts happen"), Nights > 50 && Nights < 450);
	TestEqual(TEXT("All four titles show up"), Titles.Num(), 4);

	// A night-shift worker works 23:00-07:00 and sleeps in the day.
	FPuffersResident R = Resident();
	R.ShiftMinutes = 14 * 60;
	const FPuffersLifePlan Plan = FPuffersLifeRules::BuildDay(R, OfficeArchetype(), World, Settings, 1); // Tuesday
	TestTrue(TEXT("Night plan covers 24 hours"), Contiguous(Plan));
	const int32 At2am = FPuffersLifeRules::MomentIndexAt(Plan, 2 * 60);
	TestTrue(TEXT("At work at 2am"), Plan.Moments.IsValidIndex(At2am) && Plan.Moments[At2am].Activity == EPuffersLifeActivity::Work);
	TestTrue(TEXT("Asleep at 10am"), FPuffersLifeRules::DefaultActivityAt(10 * 60, R.ShiftMinutes) == EPuffersLifeActivity::Sleep);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPuffersLifeVisitorTest, "Puffers.Life.Population.VisitorIndex",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPuffersLifeVisitorTest::RunTest(const FString& Parameters)
{
	using namespace PuffersLifeTests;
	const FPuffersLifeWorld World = MakeWorld();
	FPuffersLifeSettings Settings;
	Settings.Population = 300;
	const TArray<FPuffersLifeArchetype> Archetypes = { OfficeArchetype() };
	FPuffersLifeCensus Census;
	Census.Build(World, Archetypes, Settings);
	const FPuffersLifeVisitorIndex Index = FPuffersLifeRules::BuildVisitorIndex(Archetypes, World, Settings, Census.CloneEmpty());
	TestTrue(TEXT("Built"), Index.IsBuilt());
	TestEqual(TEXT("Everyone works at the office"), Index.At(TEXT("Office")).Num(), 300);
	TestEqual(TEXT("Everyone's favourite bar is the bar"), Index.At(TEXT("Bar")).Num(), 300);
	TestEqual(TEXT("Homes aren't in the visitor list (the census knows them)"), Index.At(TEXT("Home")).Num(), 0);
	TestEqual(TEXT("Unknown place is empty"), Index.At(TEXT("Nowhere")).Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPuffersLifeTalkTest, "Puffers.Life.Talk.WrittenLinesFallback",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPuffersLifeTalkTest::RunTest(const FString& Parameters)
{
	FPuffersTalkSettings Talk;
	FPuffersTalkLines Any;
	Any.Lines = { TEXT("Hi, I'm {first}.") };
	FPuffersTalkLines Work;
	Work.Activity = TEXT("Work");
	Work.Lines = { TEXT("Busy at {place}.") };
	FPuffersTalkLines CopWork;
	CopWork.Activity = TEXT("Work");
	CopWork.Sector = TEXT("City services");
	CopWork.Lines = { TEXT("Keep it moving, {job}'s orders.") };
	Talk.Lines = { Any, Work, CopWork };

	FPuffersResidentPersona P;
	P.Name = TEXT("Dana Reyes");
	P.JobTitle = TEXT("Patrol Officer");
	P.Sector = TEXT("City services");
	P.PlaceName = TEXT("Precinct 4");
	P.Activity = EPuffersLifeActivity::Work;
	P.Mood = TEXT("busy");
	TestEqual(TEXT("Activity + sector wins"), UPuffersScriptedTalkProvider::PickLine(Talk, P, 0), FString(TEXT("Keep it moving, Patrol Officer's orders.")));
	P.Sector = TEXT("Trades");
	TestEqual(TEXT("Then activity"), UPuffersScriptedTalkProvider::PickLine(Talk, P, 0), FString(TEXT("Busy at Precinct 4.")));
	P.Activity = EPuffersLifeActivity::Shop;
	TestEqual(TEXT("Then anything"), UPuffersScriptedTalkProvider::PickLine(Talk, P, 3), FString(TEXT("Hi, I'm Dana.")));
	TestTrue(TEXT("No lines at all still answers"), !UPuffersScriptedTalkProvider::PickLine(FPuffersTalkSettings(), P, 0).IsEmpty());
	TestTrue(TEXT("Prompt names them and their job"), P.ToPrompt().Contains(TEXT("Dana Reyes")) && P.ToPrompt().Contains(TEXT("Patrol Officer")));
	TestFalse(TEXT("No RTX check passes on this platform unless it's an RTX PC"), PLATFORM_MAC && UPuffersTalkProvider::HasNvidiaRtx());
	return true;
}

#endif
