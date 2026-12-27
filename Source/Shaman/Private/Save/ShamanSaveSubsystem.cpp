#include "Save/ShamanSaveSubsystem.h"
#include "World/ShamanTerrainActor.h"
#include "Save/ShamanSaveable.h"
#include "Save/ShamanSaveGame.h"
#include "Core/ShamanLog.h"
#include "Characters/ShamanUnitBase.h"
#include "Game/ShamanPlanetGameMode.h"
#include "MonumentActor.h"
#include "Terrain/ShamanTerrainBackend.h"
#include "Terrain/ShamanTerrainSubsystem.h"
#include "Tribes/TribeSubsystem.h"
#include "Tribes/ShamanRaidSubsystem.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"

const TCHAR* UShamanSaveSubsystem::DefaultSlot = TEXT("Quick");

void FShamanSaveContext::SerializeActorRef(FArchive& Ar, TWeakObjectPtr<AActor>& Ref) const
{
	int32 Id = INDEX_NONE;
	if (Ar.IsSaving())
	{
		if (const AActor* A = Ref.Get())
			if (const int32* Found = ActorToRecord.Find(A)) Id = *Found;
		Ar << Id;
	}
	else
	{
		Ar << Id;
		const TWeakObjectPtr<AActor>* Found = RecordToActor.Find(Id);
		Ref = Found ? *Found : nullptr;
	}
}

namespace ShamanSavePrivate
{
	IShamanSaveable* AsSaveable(UObject* O) { return O ? Cast<IShamanSaveable>(O) : nullptr; }

	void ForEachSaveableComponent(AActor* A, TFunctionRef<void(UActorComponent*, IShamanSaveable*)> Fn)
	{
		TInlineComponentArray<UActorComponent*> Comps(A);
		for (UActorComponent* C : Comps)
			if (IShamanSaveable* S = AsSaveable(C)) Fn(C, S);
	}

	template<typename TFn>
	TArray<uint8> Write(TFn&& Fn)
	{
		TArray<uint8> Bytes;
		FMemoryWriter Ar(Bytes, /*bIsPersistent*/ true);
		Fn(Ar);
		return Bytes;
	}

	template<typename TFn>
	void Read(const TArray<uint8>& Bytes, TFn&& Fn)
	{
		if (Bytes.Num() == 0) return;
		FMemoryReader Ar(Bytes, /*bIsPersistent*/ true);
		Fn(Ar);
	}
}

UShamanSaveSubsystem* UShamanSaveSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* W = WorldContext ? WorldContext->GetWorld() : nullptr;
	return W ? W->GetSubsystem<UShamanSaveSubsystem>() : nullptr;
}

AActor* UShamanSaveSubsystem::GetPlayerPawn() const
{
	const APlayerController* PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
	return PC ? PC->GetPawn() : nullptr;
}

UShamanSaveGame* UShamanSaveSubsystem::CaptureWorld(FString* OutError)
{
	using namespace ShamanSavePrivate;
	auto Fail = [OutError](const FString& Why) -> UShamanSaveGame*
	{
		if (OutError) *OutError = Why;
		UE_LOG(LogShaman, Warning, TEXT("[Save] Not saved: %s"), *Why);
		return nullptr;
	};

	UWorld* W = GetWorld();
	if (!W) return Fail(TEXT("no world"));

	UShamanSaveGame* Save = NewObject<UShamanSaveGame>(this);
	Save->Version = CurrentVersion;
	Save->SavedAt = FDateTime::UtcNow();
	Save->MapName = W->GetMapName();

	if (const AShamanGameMode* GM = W->GetAuthGameMode<AShamanGameMode>())
	{
		FString Why;
		if (!GM->SupportsSaveGame(Why)) return Fail(Why);
		Save->bHasSeeds = GM->GetLayout().bValid;
		Save->Seeds = GM->GetLayout().Seeds;
		if (const AShamanPlanetGameMode* PlanetMode = Cast<AShamanPlanetGameMode>(GM)) Save->GameLevel = PlanetMode->GameLevel;
	}
	const UShamanTerrainSubsystem* Planet = UShamanTerrainSubsystem::Get(W);
	if (Planet && Planet->IsPlanetActive()) // the generated planet, plus what spells made of it
	{
		Save->bPlanet = true;
		Save->Planet = Planet->GetPlanetSettings();
		Planet->GetEditedHeights(Save->TerrainEditIndices, Save->TerrainEditHeights);
	}
	else if (const AShamanTerrainActor* Terrain = AShamanTerrainActor::Find(W))
		Terrain->GetEditedHeights(Save->TerrainEditIndices, Save->TerrainEditHeights);

	AActor* PlayerPawn = GetPlayerPawn();
	if (const UTribeSubsystem* Tribes = W->GetSubsystem<UTribeSubsystem>())
		if (Tribes->IsLevelLost()) return Fail(TEXT("your tribe is defeated")); // a dead Shaman can be saved, a lost level can't

	// Pass 1: ids for everything that will be saved, so references between them can be written.
	FShamanSaveContext Ctx;
	Ctx.Version = CurrentVersion;
	TArray<AActor*> Saved;
	for (TActorIterator<AActor> It(W); It; ++It)
	{
		AActor* A = *It;
		IShamanSaveable* S = AsSaveable(A);
		if (!S || !IsValid(A) || A->IsPendingKillPending() || !S->ShouldSave()) continue;
		Ctx.ActorToRecord.Add(A, Saved.Num());
		Saved.Add(A);
	}

	// Pass 2: records.
	Save->Actors.Reserve(Saved.Num());
	for (int32 Id = 0; Id < Saved.Num(); ++Id)
	{
		AActor* A = Saved[Id];
		IShamanSaveable* S = AsSaveable(A);
		FShamanSavedActor& R = Save->Actors.AddDefaulted_GetRef();
		R.RecordId = Id;
		R.Class = FSoftClassPath(A->GetClass());
		R.Transform = A->GetActorTransform();
		R.SpawnPhase = S->GetSaveSpawnPhase();
		R.bPlayerPawn = A == PlayerPawn;
		R.Identity = Write([S](FArchive& Ar) { S->SerializeSaveIdentity(Ar); });
		R.State = Write([S, &Ctx](FArchive& Ar) { S->SerializeSaveState(Ar, Ctx); });
		ForEachSaveableComponent(A, [&R, &Ctx](UActorComponent* C, IShamanSaveable* CS)
		{
			FShamanSavedComponent& SC = R.Components.AddDefaulted_GetRef();
			SC.Name = C->GetFName();
			SC.Data = Write([CS, &Ctx](FArchive& Ar) { CS->SerializeSaveState(Ar, Ctx); });
		});
	}

	if (const UTribeSubsystem* Tribes = W->GetSubsystem<UTribeSubsystem>())
		Tribes->GetSaveStates(Save->Tribes, Save->bLevelWon);
	if (const UShamanRaidSubsystem* RaidSystem = UShamanRaidSubsystem::Get(W)) RaidSystem->GetSaveStates(Save->Raids, Ctx);

	UE_LOG(LogShaman, Log, TEXT("[Save] Captured %d actors, %d tribes (version %d, seed %d)."),
		Save->Actors.Num(), Save->Tribes.Num(), Save->Version, Save->Seeds.WorldSeed);
	return Save;
}

bool UShamanSaveSubsystem::RestoreWorld(const UShamanSaveGame* Save, FString* OutError)
{
	using namespace ShamanSavePrivate;
	auto Fail = [OutError](const FString& Why)
	{
		if (OutError) *OutError = Why;
		UE_LOG(LogShaman, Warning, TEXT("[Save] Not loaded: %s"), *Why);
		return false;
	};

	UWorld* W = GetWorld();
	if (!W) return Fail(TEXT("no world"));
	if (!Save) return Fail(TEXT("no save"));
	if (Save->Version < 1 || Save->Version > CurrentVersion)
		return Fail(FString::Printf(TEXT("save version %d is not supported (this build reads 1..%d)"), Save->Version, CurrentVersion));

	AShamanGameMode* GM = W->GetAuthGameMode<AShamanGameMode>();
	if (GM)
	{
		FString Why;
		if (!GM->SupportsSaveGame(Why)) return Fail(Why);
		// Other tribes and unlocks: the level has to be running already.
		const AShamanPlanetGameMode* PlanetMode = Cast<AShamanPlanetGameMode>(GM);
		if (Save->GameLevel != (PlanetMode ? PlanetMode->GameLevel : 0))
			return Fail(Save->GameLevel > 0 ? FString::Printf(TEXT("that game was saved on level %d: type ShamanLevel %d first"), Save->GameLevel, Save->GameLevel) : FString(TEXT("that game was saved in a sandbox: type ShamanLevel 0 first")));
		if (Save->bHasSeeds && !(GM->GetLayout().Seeds == Save->Seeds))
		{
			UE_LOG(LogShaman, Log, TEXT("[Save] Regenerating the saved world (seed %d)."), Save->Seeds.WorldSeed);
			GM->RegenerateWorldFromSeeds(Save->Seeds);
			if (!(GM->GetLayout().Seeds == Save->Seeds)) return Fail(TEXT("the saved world could not be regenerated from its seeds"));
		}
	}
	UShamanTerrainSubsystem* Planet = UShamanTerrainSubsystem::Get(W);
	if (Save->bPlanet != (Planet && Planet->IsPlanetActive())) return Fail(Save->bPlanet ? TEXT("that game was saved on a planet") : TEXT("that game was saved on a flat map"));
	const UTribeSubsystem* Present = W->GetSubsystem<UTribeSubsystem>();
	if (Present && Save->Tribes.Num() > 0 && Present->GetNumTribes() > 0 && Save->Tribes.Num() != Present->GetNumTribes())
		return Fail(TEXT("that game was saved on a map with other tribes: open that map first"));
	if (Save->bPlanet)
	{
		if (!FPlanetSettings::StaticStruct()->CompareScriptStruct(&Planet->GetPlanetSettings(), &Save->Planet, PPF_None))
		{
			UE_LOG(LogShaman, Log, TEXT("[Save] Regenerating the saved planet (seed %d)."), Save->Planet.Seed);
			if (AShamanPlanetGameMode* PlanetMode = Cast<AShamanPlanetGameMode>(GM)) PlanetMode->RegeneratePlanet(Save->Planet);
			else Planet->InitializeTerrain(Planet->GetBackend()->GetClass(), Save->Planet);
			if (!Planet->IsPlanetActive()) return Fail(TEXT("the saved planet could not be regenerated"));
		}
		Planet->SetEditedHeights(Save->TerrainEditIndices, Save->TerrainEditHeights);
	}
	// Terrain as saved: the generated heights plus the saved spell edits (an older save has none, so this also undoes this
	// session's edits). Before any actor is placed back on it.
	if (AShamanTerrainActor* Terrain = AShamanTerrainActor::Find(W))
		Terrain->ApplyEditedHeights(Save->TerrainEditIndices, Save->TerrainEditHeights);

	// 1. Clear the current population of saveable actors. The player's pawn stays (it is possessed).
	AActor* PlayerPawn = GetPlayerPawn();
	{
		TArray<AActor*> ToDestroy;
		for (TActorIterator<AActor> It(W); It; ++It)
			if (*It != PlayerPawn && AsSaveable(*It) && !It->IsPendingKillPending())
			{
				// Older saves know nothing of monuments: this world's stay, on the ground as it was saved.
				if (AMonumentActor* Monument = Save->Version < 22 ? Cast<AMonumentActor>(*It) : nullptr) Monument->SettleOnGround();
				else ToDestroy.Add(*It);
			}
		for (AActor* A : ToDestroy) A->Destroy();
	}

	// 2. Respawn records in spawn-phase order (buildings before Shamans before followers: capacity and rosters).
	FShamanSaveContext Ctx;
	Ctx.Version = Save->Version;
	Ctx.bLoading = true;
	TArray<const FShamanSavedActor*> Order;
	for (const FShamanSavedActor& R : Save->Actors) Order.Add(&R);
	Order.StableSort([](const FShamanSavedActor& A, const FShamanSavedActor& B) { return A.SpawnPhase < B.SpawnPhase; });

	int32 Spawned = 0, Skipped = 0;
	for (const FShamanSavedActor* R : Order)
	{
		if (R->bPlayerPawn)
		{
			if (!PlayerPawn) { ++Skipped; continue; }
			if (AShamanUnitBase* Shaman = Cast<AShamanUnitBase>(PlayerPawn))
				Shaman->Reincarnate(R->Transform.GetLocation(), R->Transform.Rotator()); // revives too, if dead now
			else
				PlayerPawn->SetActorTransform(R->Transform, false, nullptr, ETeleportType::TeleportPhysics);
			Ctx.RecordToActor.Add(R->RecordId, PlayerPawn);
			continue;
		}
		FSoftClassPath ClassPath = R->Class;
		if (ClassPath.ToString().EndsWith(TEXT(".ShamanFissure"))) ClassPath = FSoftClassPath(TEXT("/Script/Shaman.ShamanFissure")); // its name before version 13
		UClass* Cls = ClassPath.TryLoadClass<AActor>();
		if (!Cls || !Cls->ImplementsInterface(UShamanSaveable::StaticClass()))
		{
			UE_LOG(LogShaman, Warning, TEXT("[Save] Skipped record %d: class %s not found or not saveable."), R->RecordId, *R->Class.ToString());
			++Skipped;
			continue;
		}
		AActor* A = W->SpawnActorDeferred<AActor>(Cls, R->Transform, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		if (!A) { ++Skipped; continue; }
		if (IShamanSaveable* S = AsSaveable(A)) Read(R->Identity, [S](FArchive& Ar) { S->SerializeSaveIdentity(Ar); });
		A->FinishSpawning(R->Transform);
		if (W->HasBegunPlay() && !A->HasActorBegunPlay()) A->DispatchBeginPlay();
		if (GM) GM->TrackSpawnedActor(A);
		Ctx.RecordToActor.Add(R->RecordId, A);
		++Spawned;
	}

	// 3. Tribe flags and pending rebirths, before unit state (a dead Shaman's PostLoad uses them).
	if (UTribeSubsystem* Tribes = W->GetSubsystem<UTribeSubsystem>())
		Tribes->RestoreSaveStates(Save->Tribes, Save->bLevelWon);

	// 4. State (every saved actor exists now, so references resolve).
	for (const FShamanSavedActor* R : Order)
	{
		AActor* A = Ctx.RecordToActor.FindRef(R->RecordId).Get();
		if (!A) continue;
		if (IShamanSaveable* S = AsSaveable(A)) Read(R->State, [S, &Ctx](FArchive& Ar) { S->SerializeSaveState(Ar, Ctx); });
		for (const FShamanSavedComponent& SC : R->Components)
		{
			UActorComponent* Match = nullptr;
			ForEachSaveableComponent(A, [&Match, &SC](UActorComponent* C, IShamanSaveable*) { if (!Match && C->GetFName() == SC.Name) Match = C; });
			if (IShamanSaveable* CS = AsSaveable(Match)) Read(SC.Data, [CS, &Ctx](FArchive& Ar) { CS->SerializeSaveState(Ar, Ctx); });
			else UE_LOG(LogShaman, Warning, TEXT("[Save] %s has no saveable component %s; its state was dropped."), *A->GetName(), *SC.Name.ToString());
		}
	}

	// 5. Side effects.
	for (const FShamanSavedActor* R : Order)
	{
		AActor* A = Ctx.RecordToActor.FindRef(R->RecordId).Get();
		if (!A) continue;
		ForEachSaveableComponent(A, [&Ctx](UActorComponent*, IShamanSaveable* CS) { CS->PostLoadSaveState(Ctx); });
		if (IShamanSaveable* S = AsSaveable(A)) S->PostLoadSaveState(Ctx);
	}
	if (UShamanRaidSubsystem* RaidSystem = UShamanRaidSubsystem::Get(W)) RaidSystem->RestoreSaveStates(Save->Raids, Ctx);

	UE_LOG(LogShaman, Log, TEXT("[Save] Restored %d actors (%d respawned, %d skipped), %d tribes (version %d, seed %d)."),
		Save->Actors.Num(), Spawned, Skipped, Save->Tribes.Num(), Save->Version, Save->Seeds.WorldSeed);
	return true;
}

bool UShamanSaveSubsystem::SaveToSlot(const FString& Slot, FString* OutError)
{
	UShamanSaveGame* Save = CaptureWorld(OutError);
	if (!Save) return false;
	if (!UGameplayStatics::SaveGameToSlot(Save, Slot, 0))
	{
		if (OutError) *OutError = FString::Printf(TEXT("could not write slot '%s'"), *Slot);
		return false;
	}
	UE_LOG(LogShaman, Log, TEXT("[Save] Saved to slot '%s'."), *Slot);
	return true;
}

bool UShamanSaveSubsystem::LoadFromSlot(const FString& Slot, FString* OutError)
{
	if (!UGameplayStatics::DoesSaveGameExist(Slot, 0))
	{
		if (OutError) *OutError = FString::Printf(TEXT("no save in slot '%s'"), *Slot);
		return false;
	}
	const UShamanSaveGame* Save = Cast<UShamanSaveGame>(UGameplayStatics::LoadGameFromSlot(Slot, 0));
	if (!Save)
	{
		if (OutError) *OutError = FString::Printf(TEXT("slot '%s' is not a SHAMAN save"), *Slot);
		return false;
	}
	return RestoreWorld(Save, OutError);
}
