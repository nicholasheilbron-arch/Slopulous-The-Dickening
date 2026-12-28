#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Buildings/BuildingRow.h"
#include "Characters/ShamanCharacter.h"
#include "Game/ShamanLevels.h"
#include "MonumentActor.h"
#include "Navigation/ShamanSurfaceNavigation.h"
#include "Player/ShamanPlayerController.h"
#include "SpellEffectDispatcherComponent.h"
#include "UI/ShamanSpellPanel.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "ProgressionComponent.h"
#include "Save/ShamanSaveGame.h"
#include "Save/ShamanSaveSubsystem.h"
#include "SpellComponent.h"
#include "SpellRow.h"
#include "Tribes/ShamanSettlementAISubsystem.h"
#include "UObject/StrongObjectPtr.h"
#include "ShamanPlanetRaidWorld.h"

/** The levels of the game: what each unlocks for the player, and which enemies it has. */
namespace ShamanLevelTestsPrivate
{
	using namespace ShamanPlanetRaidsPrivate;

	/** A level as the game starts it. */
	struct FLevelGame : public FRaidPlanet
	{
		explicit FLevelGame(int32 Level) : FRaidPlanet(TSubclassOf<AShamanPlanetGameMode>(AShamanPlanetGameMode::StaticClass()), Level) {}
		AShamanCharacter* Shaman(int32 Tribe) const { return Cast<AShamanCharacter>(W.Tribes->GetShaman(Tribe)); }
		/** The monument with this to give; null if there is none (any more). */
		AMonumentActor* Giving(FName What) const
		{
			for (TActorIterator<AMonumentActor> It(W.World); It; ++It) if (IsValid(*It) && !It->IsSpent() && It->RewardId == What) return *It;
			return nullptr;
		}
		EShamanSpellSlotState Tile(FName Spell) const
		{
			const FShamanSpellPanelModel M = FShamanSpellPanelModel::Build(Shaman(0)->Spells, Shaman(0)->EffectDispatcher, NAME_None);
			const int32 I = M.FindSlot(Spell);
			return I == INDEX_NONE ? EShamanSpellSlotState::Unimplemented : M.Slots[I].State;
		}
	};

	const TCHAR* const Huts[] = { TEXT("WarriorHut"), TEXT("FireWarriorHut"), TEXT("Temple"), TEXT("GuardTower"), TEXT("BoatHut") };
}
using namespace ShamanLevelTestsPrivate;

#define SHAMAN_LEVEL_TEST(Class, Name) IMPLEMENT_SIMPLE_AUTOMATION_TEST(Class, Name, EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

SHAMAN_LEVEL_TEST(FShamanUnlockRulesTest, "Shaman.Levels.Rules")
bool FShamanUnlockRulesTest::RunTest(const FString& Parameters)
{
	const TArray<FName> Always = { TEXT("House") };
	FTribeUnlocks U;
	TestEqual(TEXT("A test map: everything"), U.GetMaxLevel(TEXT("Temple"), Always), (int32)FTribeUnlocks::Everything);
	U.bLimited = true;
	TestEqual(TEXT("On a level: locked"), U.GetMaxLevel(TEXT("Temple"), Always), 0);
	TestEqual(TEXT("...but for houses"), U.GetMaxLevel(TEXT("House"), Always), (int32)FTribeUnlocks::Everything);
	U.Unlock({ TEXT("Temple"), 2 });
	U.Unlock({ TEXT("Temple"), 1 });
	TestEqual(TEXT("Never less than it was"), U.GetMaxLevel(TEXT("Temple"), Always), 2);
	U.Unlock({ TEXT("House"), 3 });
	TestEqual(TEXT("A level can hold houses back too"), U.GetMaxLevel(TEXT("House"), Always), 3);
	return true;
}

static void CheckLevels(FAutomationTestBase& Test, const UShamanGameData& Source, const TCHAR* Hint)
{
	const int32 Num = FShamanLevels::Num(Source);
	if (!Test.TestTrue(FString::Printf(TEXT("There are levels%s"), Hint), Num > 0)) return;
	auto CheckTribe = [&](const FTribeDefinition& T, const FString& Where)
	{
		for (const FBuildingUnlock& B : T.Unlocks.Buildings)
		{
			const FBuildingRow* R = Source.BuildingTable->FindRow<FBuildingRow>(B.Id, TEXT("Test"), false);
			Test.TestTrue(FString::Printf(TEXT("%s: %s has a level %d"), *Where, *B.Id.ToString(), B.Level), R && R->bPlayerBuildable && B.Level >= 1 && B.Level <= R->Upgrades.Num() + 1);
		}
		for (const FName& Id : T.StartingSpells)
		{
			const FSpellRow* R = Source.SpellTable->FindRow<FSpellRow>(Id, TEXT("Test"), false);
			Test.TestTrue(FString::Printf(TEXT("%s: %s is a spell, and not a god's"), *Where, *Id.ToString()), R && !R->bGodTier);
		}
	};
	// The PM's order for the first ten levels: what the Vaults of each teach, and what is known when it starts.
	const TCHAR* const Vaults[] = { TEXT("WarriorHut"), TEXT("Swarm"), TEXT("Temple"), TEXT("GuardTower Lightning"), TEXT(""), TEXT("Convert LandBridge"), TEXT("Invisibility"), TEXT("FireWarriorHut"), TEXT("BoatHut"), TEXT("") };
	const TCHAR* const Start[] = { TEXT("Blast"), TEXT("Blast WarriorHut"), TEXT("Blast Swarm WarriorHut"), TEXT("Blast Swarm WarriorHut Temple"), TEXT("Blast Swarm Lightning WarriorHut Temple GuardTower"),
		TEXT("Blast Swarm Lightning WarriorHut Temple GuardTower"), TEXT("Blast Swarm Lightning Convert LandBridge WarriorHut Temple GuardTower"),
		TEXT("Blast Swarm Lightning Convert LandBridge Invisibility WarriorHut Temple GuardTower"), TEXT("Blast Swarm Lightning Convert LandBridge Invisibility WarriorHut Temple GuardTower FireWarriorHut"),
		TEXT("Blast Swarm Lightning Convert LandBridge Invisibility WarriorHut Temple GuardTower FireWarriorHut BoatHut") };
	auto Known = [](const FTribeDefinition& T)
	{
		TArray<FString> Out;
		for (const FName& Id : T.StartingSpells) Out.Add(Id.ToString());
		for (const FBuildingUnlock& B : T.Unlocks.Buildings) Out.Add(B.Id.ToString());
		return FString::Join(Out, TEXT(" "));
	};
	auto Taught = [](const FShamanLevelRow& Row)
	{
		TArray<FString> Out;
		for (const FLevelMonument& M : Row.Monuments) if (M.Kind == TEXT("VaultOfKnowledge")) Out.Add((M.Building.IsNone() ? M.Spell : M.Building).ToString());
		return FString::Join(Out, TEXT(" "));
	};
	for (int32 L = 1; L <= Num; ++L)
	{
		UShamanGameData* Data = DuplicateObject<UShamanGameData>(&Source, GetTransientPackage());
		if (!Test.TestTrue(FString::Printf(TEXT("Level %d%s"), L, Hint), FShamanLevels::Apply(*Data, L))) return;
		const FTribeDefinition& Mine = Data->Tribes[0];
		const FString Where = FString::Printf(TEXT("Level %d"), L);
		Test.TestTrue(Where + TEXT(": the player's tribe, and an enemy"), Mine.bPlayerControlled && Mine.Unlocks.bLimited && Data->Tribes.Num() > 1);
		Test.TestEqual(Where + TEXT(": houses at every level"), Mine.Unlocks.GetMaxLevel(TEXT("House"), Data->AlwaysUnlockedBuildings), (int32)FTribeUnlocks::Everything);
		Test.TestTrue(Where + TEXT(": Blast first"), Mine.StartingSpells.Num() > 0 && Mine.StartingSpells[0] == TEXT("Blast"));
		CheckTribe(Mine, Where);
		const FShamanLevelRow& Row = *FShamanLevels::Find(Source, L);
		Test.TestEqual(Where + TEXT(": known from the start"), Known(Mine), L <= 10 ? FString(Start[L - 1]) : Known(Mine));
		Test.TestEqual(Where + TEXT(": its Vaults"), Taught(Row), L <= 10 ? FString(Vaults[L - 1]) : Taught(Row));
		for (const FLevelMonument& M : Row.Monuments)
		{
			Test.TestTrue(Where + TEXT(": a monument gives one thing"), M.Spell.IsNone() != M.Building.IsNone() && Source.MonumentTable->GetRowMap().Contains(M.Kind));
			Test.TestTrue(Where + TEXT(": ...that isn't known yet"), M.Building.IsNone() ? !Mine.StartingSpells.Contains(M.Spell) : Mine.Unlocks.GetMaxLevel(M.Building, Data->AlwaysUnlockedBuildings) == 0);
		}
		for (int32 T = 1; T < Data->Tribes.Num(); ++T)
		{
			const FTribeDefinition& E = Data->Tribes[T];
			Test.TestTrue(Where + TEXT(": an enemy with a name, that isn't you and has limits"), !E.DisplayName.IsEmpty() && !E.bPlayerControlled && E.Unlocks.bLimited && E.StartingSpells.Num() > 0);
			CheckTribe(E, Where + TEXT(", ") + E.DisplayName.ToString());
			const int32 Boats = E.Unlocks.GetMaxLevel(TEXT("BoatHut"), Data->AlwaysUnlockedBuildings);
			Test.TestTrue(Where + TEXT(": enemies have boats from level 9 on, and room in their plan to build them"), L < 9 ? Boats == 0 : (Boats == 0 || E.Settlement.bKeepGrowing || E.Settlement.BuildOrder.Contains(TEXT("BoatHut"))));
		}
	}
	// The level about Preachers: three houses and a temple, and no more.
	UShamanGameData* Data = DuplicateObject<UShamanGameData>(&Source, GetTransientPackage());
	FShamanLevels::Apply(*Data, 3);
	Test.TestTrue(TEXT("Level 3: a fixed plan is read in full"), Data->Tribes[1].Settlement.BuildOrder.Num() == 5 && !Data->Tribes[1].Settlement.bKeepGrowing
		&& Data->Tribes[1].Raids.MaxRaiders == 5 && Data->Tribes[1].Settlement.ArmyMix.Num() == 3);
	FShamanLevels::Apply(*Data, 9);
	Test.TestTrue(TEXT("Level 9: Red goes for boats early, the rest of its plan is as always"), Data->Tribes[1].Settlement.TrainedForVehicles == 4 && Data->Tribes[1].Settlement.bKeepGrowing && Data->Tribes[1].Settlement.BuildOrder.Num() == FSettlementAIConfig().BuildOrder.Num());
	const FShamanLevelRow* Fifth = FShamanLevels::Find(Source, 5);
	Test.TestTrue(TEXT("Level 5: a Stone Head"), Fifth && Fifth->Monuments.Num() == 1 && Fifth->Monuments[0].Kind == TEXT("StoneHead") && Fifth->Monuments[0].Place == EMonumentPlace::Between && Fifth->Monuments[0].Charges == 3);
	Test.TestFalse(TEXT("No level 0"), FShamanLevels::Apply(*Data, 0));
	Test.TestFalse(TEXT("None past the last"), FShamanLevels::Apply(*Data, Num + 1));
}

SHAMAN_LEVEL_TEST(FShamanLevelDataTest, "Shaman.Levels.Data")
bool FShamanLevelDataTest::RunTest(const FString& Parameters)
{
	FTribeTestWorld W;
	FString Csv;
	if (!TestTrue(TEXT("Levels.csv"), FFileHelper::LoadFileToString(Csv, *(FPaths::ProjectContentDir() / TEXT("Data/Levels.csv"))))) return false;
	UDataTable* Table = NewObject<UDataTable>();
	Table->RowStruct = FShamanLevelRow::StaticStruct();
	for (const FString& Problem : Table->CreateTableFromCSVString(Csv)) AddError(Problem);
	CheckLevels(*this, *W.Data, TEXT(" (reimport Levels.csv)"));
	UShamanGameData* FromCsv = DuplicateObject<UShamanGameData>(W.Data, GetTransientPackage());
	FromCsv->LevelTable = Table;
	CheckLevels(*this, *FromCsv, TEXT(" in the CSV"));
	return true;
}

SHAMAN_LEVEL_TEST(FShamanHousePriceTest, "Shaman.Levels.HousePrices")
bool FShamanHousePriceTest::RunTest(const FString& Parameters)
{
	FTribeTestWorld W;
	const FBuildingRow* House = W.Data->BuildingTable ? W.Data->BuildingTable->FindRow<FBuildingRow>(TEXT("House"), TEXT("Test"), false) : nullptr;
	if (!TestTrue(TEXT("A house has five levels"), House && House->Upgrades.Num() == 4)) return false;
	for (int32 L = 1; L <= 5; ++L)
	{
		const FResourceCost& C = L == 1 ? House->Cost : House->Upgrades[L - 2].Cost;
		TestTrue(FString::Printf(TEXT("Level %d: wood"), L), C.Wood > 0);
		TestTrue(FString::Printf(TEXT("Level %d: %s"), L, L <= 3 ? TEXT("no stone") : TEXT("stone too")), (C.Stone > 0) == (L >= 4));
		TestTrue(FString::Printf(TEXT("Level %d: nothing else"), L), C.Food == 0 && C.Ore == 0 && C.Obsidian == 0 && C.Incense == 0);
	}
	return true;
}

SHAMAN_LEVEL_TEST(FShamanLevelPlayTest, "Shaman.Planet.Levels.Player")
bool FShamanLevelPlayTest::RunTest(const FString& Parameters)
{
	FLevelGame G(5); // Warrior huts to level 2, temples and towers to level 1; no Fire Warriors, no boats
	const AShamanCharacter* S = G.Shaman(0);
	if (!TestTrue(TEXT("The level's tribes"), G.Mode->GameLevel == 5 && S && G.W.Tribes->GetNumTribes() == 2)) return false;
	TestTrue(TEXT("Her spells: those of the Vaults before"), S->Spells->KnownSpellIds.Num() == 3 && S->Spells->IsPermanentSpell(TEXT("Swarm")) && S->Spells->IsPermanentSpell(TEXT("Lightning")));
	const FVector Home = G.Circle(0)->GetActorLocation();
	UShamanConstructionSubsystem* Building = UShamanConstructionSubsystem::Get(G.W.World);
	TestFalse(TEXT("A house can go somewhere"), G.FindPlace(TEXT("House"), Home).IsZero());
	const FVector HutAt = G.FindPlace(TEXT("WarriorHut"), Home);
	TestFalse(TEXT("A Warrior hut too"), HutAt.IsZero());
	TestTrue(TEXT("A boat hut is locked"), Building->CheckPlacement(0, TEXT("BoatHut"), Home).Result == EPlacementResult::Locked);
	FPlacementCheck Check;
	TestNull(TEXT("...and can't be placed"), Building->PlaceSite(0, TEXT("BoatHut"), HutAt, 0.f, Check));

	ABuildingActor* Hut = G.PutAt(TEXT("WarriorHut"), 0, HutAt);
	TestTrue(TEXT("Level 2 can be ordered"), Hut->CanOrderUpgrade() && !Hut->IsNextLevelLocked());
	ABuildingActor* Temple = G.PutAt(TEXT("Temple"), 0, G.FindPlace(TEXT("Temple"), Home));
	TestTrue(TEXT("A temple stays at level 1"), Temple->IsNextLevelLocked() && !Temple->GetNextUpgrade() && !Temple->OrderUpgrade());

	// What a monument teaches comes on top.
	S->FindComponentByClass<UProgressionComponent>()->UnlockBuilding(TEXT("BoatHut"));
	TestEqual(TEXT("Taught: a boat hut of level 1"), G.W.Tribes->GetMaxBuildingLevel(0, TEXT("BoatHut")), 1);
	TestEqual(TEXT("Not for the enemy"), G.W.Tribes->GetMaxBuildingLevel(1, TEXT("BoatHut")), 0);

	// A save belongs to its level.
	UShamanSaveSubsystem* Saves = UShamanSaveSubsystem::Get(G.W.World);
	const TStrongObjectPtr<UShamanSaveGame> Save(Saves->CaptureWorld());
	if (!TestTrue(TEXT("Saved with its level"), Save.IsValid() && Save->GameLevel == 5)) return false;
	FString Why;
	G.Mode->GameLevel = 2;
	TestFalse(TEXT("Not loaded into another"), Saves->RestoreWorld(Save.Get(), &Why));
	TestTrue(TEXT("...and it says what to do: ") + Why, Why.Contains(TEXT("ShamanLevel 5")));
	G.Mode->GameLevel = 5;
	TestTrue(TEXT("Loaded into its own"), Saves->RestoreWorld(Save.Get(), &Why));
	return true;
}

SHAMAN_LEVEL_TEST(FShamanLevelVaultTest, "Shaman.Planet.Levels.Vaults")
bool FShamanLevelVaultTest::RunTest(const FString& Parameters)
{
	const FName Hut = TEXT("WarriorHut"), Swarm = TEXT("Swarm");
	{
		FLevelGame G(1); // a Vault that teaches the Warrior hut
		AShamanCharacter* S = G.Shaman(0);
		AMonumentActor* Vault = G.Giving(Hut);
		if (!TestTrue(TEXT("The Vault stands"), S && Vault && Vault->IsTeacher() && !Vault->MakesIncense())) return false;
		AShamanPlayerController* PC = G.W.World->SpawnActor<AShamanPlayerController>();
		PC->SetAsLocalPlayerController(); // or the engine won't move her
		static_cast<APlayerController*>(PC)->InitInputSystem();
		PC->Possess(S);
		auto Play = [&](float Seconds) { for (float s = 0.f; s < Seconds; s += 0.05f) { static_cast<APlayerController*>(PC)->PlayerTick(0.05f); G.Run(0.05f); } }; // nobody at the keyboard: ticked by hand
		TestTrue(TEXT("Panel: a question mark for the Warrior hut"), PC->IsBuildingLocked(Hut) && AMonumentActor::IsBuildingTaughtHere(G.W.World, Hut));
		TestTrue(TEXT("...and nothing for a temple"), PC->IsBuildingLocked(TEXT("Temple")) && !AMonumentActor::IsBuildingTaughtHere(G.W.World, TEXT("Temple")));
		TestTrue(TEXT("...nor for Swarm"), G.Tile(Swarm) == EShamanSpellSlotState::Locked);
		TestFalse(TEXT("Braves can't learn it"), PC->CommandWorship(G.Braves(0), Vault));
		if (!TestTrue(TEXT("The Shaman is sent"), PC->CommandWorship({ S }, Vault))) return false;
		int32 Took = 0;
		for (; Took < 120 && !S->GetWorshipped(); ++Took) Play(1.f);
		if (!TestTrue(FString::Printf(TEXT("She walks there and worships (%d s)"), Took), S->GetWorshipped() == Vault)) return false;
		Play(10.f);
		const float Half = Vault->GetProgress01();
		TestTrue(FString::Printf(TEXT("It takes a while (%.2f)"), Half), Half > 0.2f && Half < 0.6f && PC->IsBuildingLocked(Hut));
		PC->CommandMove({ S }, G.Circle(0)->GetActorLocation());
		Play(3.f);
		TestTrue(TEXT("Another order ends it; what she did stays"), !S->GetWorshipped() && Vault->GetProgress01() >= Half && Vault->GetProgress01() < Half + 0.1f);
		PC->CommandWorship({ S }, Vault);
		for (Took = 0; Took < 90 && !Vault->IsSpent(); ++Took) Play(1.f);
		TestTrue(FString::Printf(TEXT("Learned (%d s)"), Took), Vault->IsSpent() && !PC->IsBuildingLocked(Hut) && !AMonumentActor::IsBuildingTaughtHere(G.W.World, Hut));
		TestEqual(TEXT("At level 1"), G.W.Tribes->GetMaxBuildingLevel(0, Hut), 1);
		TestFalse(TEXT("Nothing more to get"), PC->CommandWorship({ S }, Vault));
		TestEqual(TEXT("The enemy learned nothing"), G.W.Tribes->GetMaxBuildingLevel(1, Hut), 0);

		// Saved and loaded: still known, the Vault still empty.
		UShamanSaveSubsystem* Saves = UShamanSaveSubsystem::Get(G.W.World);
		const TStrongObjectPtr<UShamanSaveGame> Save(Saves->CaptureWorld());
		FString Why;
		if (!TestTrue(TEXT("Loaded"), Save.IsValid() && Saves->RestoreWorld(Save.Get(), &Why))) return false;
		TestTrue(TEXT("After loading: known"), G.W.Tribes->GetMaxBuildingLevel(0, Hut) == 1 && !G.Giving(Hut));
	}
	{
		FLevelGame G(2); // a spell this time, with E as in Shaman mode
		AShamanCharacter* S = G.Shaman(0);
		AMonumentActor* Vault = G.Giving(Swarm);
		if (!TestTrue(TEXT("Level 2: a Vault for Swarm"), S && Vault)) return false;
		TestTrue(TEXT("Panel: a question mark for Swarm"), G.Tile(Swarm) == EShamanSpellSlotState::Discoverable);
		Vault->Interact(S);
		TestNull(TEXT("Not from afar"), S->GetWorshipped());
		const FVector Beside = FShamanSpace::OffsetAlongGround(G.W.World, Vault->GetActorLocation(), FVector2D(300.f, 0.f));
		S->SetActorLocation(FShamanGround(G.W.World).PointAt(Beside) + FShamanSpace::GetUp(G.W.World, Beside) * 95.f, false, nullptr, ETeleportType::TeleportPhysics);
		G.Run(1.f);
		Vault->Interact(S);
		TestTrue(TEXT("Beside it"), S->GetWorshipped() == Vault);
		G.Run(35.f);
		TestTrue(TEXT("Swarm learned"), S->Spells->IsPermanentSpell(Swarm) && G.Tile(Swarm) == EShamanSpellSlotState::Available && !S->GetWorshipped());
	}
	{
		FLevelGame G(5); // a Stone Head
		AShamanCharacter* S = G.Shaman(0);
		const FName Firestorm = TEXT("Firestorm");
		AMonumentActor* Head = G.Giving(Firestorm);
		if (!TestTrue(TEXT("Level 5: a Stone Head with Firestorm"), S && Head && !Head->IsTeacher())) return false;
		const FVector Beside = FShamanSpace::OffsetAlongGround(G.W.World, Head->GetActorLocation(), FVector2D(300.f, 0.f));
		S->SetActorLocation(FShamanGround(G.W.World).PointAt(Beside) + FShamanSpace::GetUp(G.W.World, Beside) * 95.f, false, nullptr, ETeleportType::TeleportPhysics);
		G.Run(1.f);
		TestTrue(TEXT("She worships it"), S->StartWorship(Head));
		G.Run(45.f);
		const int32 Slots = S->Spells->GetMaxCharges(Firestorm);
		TestEqual(TEXT("As many charges as she can hold"), S->Spells->GetTemporaryCharges(Firestorm), FMath::Min(3, Slots));
		TestTrue(TEXT("None wasted: the rest stays in it"), Slots >= 3 || (!Head->IsSpent() && !S->GetWorshipped()));
		TestFalse(TEXT("Lent, not learned"), S->Spells->IsPermanentSpell(Firestorm));
	}
	return true;
}

SHAMAN_LEVEL_TEST(FShamanLevelEnemyTest, "Shaman.Planet.Levels.Enemy")
bool FShamanLevelEnemyTest::RunTest(const FString& Parameters)
{
	FLevelGame G(2); // the enemy has Warrior huts of level 1, and otherwise houses and campfires
	UTribeComponent* T = G.W.Tribes->GetTribeComponent(1);
	if (!TestNotNull(TEXT("The enemy"), T)) return false;
	G.StartPlaying();
	auto Fill = [T]() { for (EResourceType R : GShamanResources) T->AddResource(R, 12, TEXT("Test")); }; // it lacks nothing: only the level holds it back
	Fill();
	bool bHut = false, bTrained = false;
	TArray<FString> Wrong;
	for (int32 s = 0; s < 420; s += 5)
	{
		if (s % 120 == 0) Fill();
		G.Run(5.f);
		for (const ABuildingActor* B : G.W.Tribes->GetBuildings(1))
		{
			if (B->IsReincarnationSite()) continue;
			bHut |= B->BuildingId == TEXT("WarriorHut") && B->IsComplete();
			if (G.W.Tribes->GetMaxBuildingLevel(1, B->BuildingId) == 0) Wrong.AddUnique(B->BuildingId.ToString());
			if (B->IsTrainingBuilding() && (B->GetHouseLevel() > 0 || B->IsUpgradeOrdered())) Wrong.AddUnique(TEXT("a better hut"));
		}
		for (const AShamanUnitBase* U : G.W.Tribes->GetFollowers(1))
		{
			bTrained |= U->UnitId == G.W.Data->WarriorUnitId;
			if (U->UnitId != G.W.Data->WarriorUnitId && U->UnitId != G.W.Data->BraveUnitId) Wrong.AddUnique(U->UnitId.ToString());
		}
	}
	TestTrue(TEXT("It builds its Warrior hut"), bHut);
	TestTrue(TEXT("...and trains Warriors"), bTrained);
	TestEqual(TEXT("Nothing that is locked: ") + FString::Join(Wrong, TEXT(", ")), Wrong.Num(), 0);
	TestTrue(TEXT("Its Shaman knows Blast alone"), G.Shaman(1) && G.Shaman(1)->Spells->KnownSpellIds.Num() == 1);
	return true;
}

SHAMAN_LEVEL_TEST(FShamanLevelPlanetsTest, "Shaman.Planet.Levels.Worlds")
bool FShamanLevelPlanetsTest::RunTest(const FString& Parameters)
{
	int32 Num = 0;
	{ FTribeTestWorld W; Num = FShamanLevels::Num(*W.Data); }
	for (int32 L = 1; L <= Num; ++L)
	{
		FLevelGame G(L);
		const int32 Tribes = G.Mode->GetGameData()->Tribes.Num();
		TestTrue(FString::Printf(TEXT("Level %d: its tribes, awake"), L), Tribes == G.W.Tribes->GetNumTribes() && Tribes > 1 && !G.Mode->bEnemyPassive);
		FString Far;
		for (int32 T = 1; T < Tribes; ++T)
		{
			const bool bThere = G.Circle(T) && G.Shaman(T);
			TestTrue(FString::Printf(TEXT("Level %d: tribe %d found land it can be reached on"), L, T), bThere);
			if (bThere) Far += FString::Printf(TEXT(" %.0f m"), FShamanSpace::HorizontalDistance(G.W.World, G.Circle(0)->GetActorLocation(), G.Circle(T)->GetActorLocation()) / 100.f);
		}
		// What the level teaches can be reached on foot, and stands where the level says.
		const FShamanLevelRow& Row = *FShamanLevels::Find(*G.Mode->GetGameData(), L);
		const FVector Home = G.Circle(0)->GetActorLocation(), Enemy = G.Circle(1) ? G.Circle(1)->GetActorLocation() : Home;
		for (const FLevelMonument& M : Row.Monuments)
		{
			const FName What = M.Building.IsNone() ? M.Spell : M.Building;
			const AMonumentActor* A = G.Giving(What);
			if (!TestNotNull(FString::Printf(TEXT("Level %d: the monument for %s"), L, *What.ToString()), A)) continue;
			const FShamanSurfacePath Way = FShamanSurfaceNavigation::Get().FindPath(*G.T, Home, A->GetActorLocation());
			const float ToHome = FShamanSpace::HorizontalDistance(G.W.World, Home, A->GetActorLocation()), ToEnemy = FShamanSpace::HorizontalDistance(G.W.World, Enemy, A->GetActorLocation());
			TestTrue(FString::Printf(TEXT("Level %d: %s can be walked to"), L, *What.ToString()), Way.bValid && !Way.bPartial);
			TestTrue(FString::Printf(TEXT("Level %d: %s in its place (%.0f from home, %.0f from the enemy)"), L, *What.ToString(), ToHome, ToEnemy), (M.Place == EMonumentPlace::NearEnemy) == (ToEnemy < ToHome));
			Far += FString::Printf(TEXT(", %s %.0f m / %.0f m"), *What.ToString(), ToHome / 100.f, ToEnemy / 100.f);
		}
		float Water = 0.f; // nearest to the start, for the boats
		for (float R = 500.f; R < 12000.f && Water == 0.f; R += 250.f)
			for (int32 i = 0; i < 32 && Water == 0.f; ++i)
				if (G.T->GetWaterDepthAt(FShamanGround(G.W.World).PointAt(FShamanSpace::OffsetAlongGround(G.W.World, G.Circle(0)->GetActorLocation(), FVector2D(FMath::Cos(i * PI / 16.f), FMath::Sin(i * PI / 16.f)) * R))) > 60.f) Water = R;
		AddInfo(FString::Printf(TEXT("LEVEL %d seed %d: enemies%s, deep water at %.0f m"), L, G.Mode->Planet.Seed, *Far, Water / 100.f));
		UE_LOG(LogTemp, Display, TEXT("LEVEL %d seed %d: enemies%s, deep water at %.0f m"), L, G.Mode->Planet.Seed, *Far, Water / 100.f);
	}
	return true;
}

#endif
