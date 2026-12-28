#pragma once
#include "CoreMinimal.h"
#include "Game/ShamanGameMode.h"
#include "Terrain/TerrainTypes.h"
#include "Tribes/TribeEconomy.h"
#include "World/PlanetResources.h"
#include "ShamanPlanetGameMode.generated.h"

class UShamanTerrainBackend;
class ABuildingActor;
class ASurfaceProbeActor;
class APlanetWaterActor;
class ADirectionalLight;

/**
 * Spherical-terrain spike game mode (milestone: UE4 spherical terrain foundation).
 * Builds a seeded planet through UShamanTerrainSubsystem (UCubeSphereTerrainBackend by default),
 * then places the player Shaman with a Reincarnation Circle (protected terrain region) and Braves, a passive enemy tribe
 * with the same some way off, a few Wildmen (Convert test) and a normal-aligned surface object on a land site.
 *
 * Use: World Settings > GameMode Override = ShamanPlanetGameMode, or open a map with
 *      ?game=/Script/Shaman.ShamanPlanetGameMode   (options: ?Seed=123  ?TerrainBackend=Analytic)
 * Console: ShamanTerrainRaise / Lower / Flatten [radius] [strength], ShamanTerrainProtectedTest, ShamanTerrainReport,
 *          ShamanTerrainSaveReload, ShamanTerrainBenchmark [count], ShamanSpawnStress [count], ShamanTerrainProbe
 */
UCLASS(Config=Game)
class SHAMAN_API AShamanPlanetGameMode : public AShamanGameMode
{
	GENERATED_BODY()
public:
	AShamanPlanetGameMode();

	UPROPERTY(EditDefaultsOnly, Config, Category="Planet") FPlanetSettings Planet;
	/** The level of the game being played (Levels.csv, from 1): its planet, its enemies, and what the player has unlocked by then.
	 *  0 = the sandbox, with everything. On the URL: ?Level=3; console: ShamanLevel 3. */
	UPROPERTY(EditDefaultsOnly, Category="Planet") int32 GameLevel = 0;
	/** Backend class. Falls back to the analytic backend (no visible ground, no terrain spells). */
	UPROPERTY(EditDefaultsOnly, Config, Category="Planet") FSoftClassPath TerrainBackendClass;
	/** The region the console command ShamanTerrainProtectedTest tries out. */
	UPROPERTY(EditDefaultsOnly, Category="Planet") float CircleProtectRadius = 700.f;
	UPROPERTY(EditDefaultsOnly, Category="Planet") int32 NumWildmen = 4;
	/** Braves each tribe starts with. */
	UPROPERTY(EditDefaultsOnly, Category="Sandbox") int32 NumBraves = 6;
	/** Every enemy tribe of the game data (one, on the sandbox map) gets a Shaman, a circle and Braves this far from the start, where there is land. */
	UPROPERTY(EditDefaultsOnly, Category="Sandbox") bool bEnemyTribe = true;
	UPROPERTY(EditDefaultsOnly, Category="Sandbox") float EnemyDistance = 7000.f;
	/** With several enemies: the least distance between any two tribes, the player's too (nearer if there is no room). 0 = no matter. */
	UPROPERTY(EditDefaultsOnly, Category="Sandbox") float TribeSpacing = 0.f;
	/** Enemies only where one can walk to from the start. */
	UPROPERTY(EditDefaultsOnly, Category="Sandbox") bool bEnemiesInReach = false;
	/** Wildmen beside every enemy circle, for a Shaman who knows Convert. */
	UPROPERTY(EditDefaultsOnly, Category="Sandbox") int32 WildmenPerEnemy = 0;
	/** The enemy never fights, casts, raids or builds. Console: ShamanEnemyPassive 0 wakes it up. */
	UPROPERTY(EditDefaultsOnly, Category="Sandbox") bool bEnemyPassive = true;
	/** The player starts with every working spell, fully charged. */
	UPROPERTY(EditDefaultsOnly, Category="Sandbox") bool bAllSpells = true;
	UPROPERTY(EditDefaultsOnly, Category="Sandbox") int32 SuperSpellCharges = 3;
	/** The player's mana comes in as with 100 working Braves (console: ShamanLockManaRegen off). */
	UPROPERTY(EditDefaultsOnly, Category="Sandbox") bool bFastMana = false;
	/** Trees, berries, stone and ore: laid out from the planet's seed. */
	UPROPERTY(EditDefaultsOnly, Category="Planet") FPlanetResourceConfig Resources;
	/** Added to the player's stockpile. Nothing: Braves gather it (console: ShamanGiveResources). */
	UPROPERTY(EditDefaultsOnly, Category="Sandbox") FResourceCost StartingResources;
	/** Spawn a directional + sky light when the level has no lights (empty test maps). */
	UPROPERTY(EditDefaultsOnly, Category="Planet") bool bSpawnLightsIfMissing = true;

	virtual void InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage) override;
	virtual void StartPlay() override;
	virtual void RestartPlayer(AController* NewPlayer) override;
	virtual void Tick(float DeltaSeconds) override;
	/** The world again on another planet (loading a save). */
	void RegeneratePlanet(const FPlanetSettings& Settings);

	UFUNCTION(Exec) void ShamanTerrainRaise(float Radius, float Strength);
	UFUNCTION(Exec) void ShamanTerrainLower(float Radius, float Strength);
	UFUNCTION(Exec) void ShamanTerrainFlatten(float Radius, float Height);
	UFUNCTION(Exec) void ShamanTerrainProtectedTest();
	UFUNCTION(Exec) void ShamanTerrainReport();
	UFUNCTION(Exec) void ShamanTerrainSaveReload();
	UFUNCTION(Exec) void ShamanTerrainBenchmark(int32 Count);
	UFUNCTION(Exec) void ShamanSpawnStress(int32 Count);
	UFUNCTION(Exec) void ShamanTerrainProbe();
	UFUNCTION(Exec) void ShamanEnemyPassive(bool bPassive);
	/** Wakes the enemy and films its village from above: a screenshot now and every EverySeconds of game time (Saved/Screenshots),
	 *  with the frame time since the last one in the log. The game ends after Shots of them. Tools/film_enemy_village.ps1 runs it. */
	UFUNCTION(Exec) void ShamanFilmVillage(float EverySeconds, int32 Shots);
	/** To try raids without waiting: a small village for the player, an army of Fighters for the enemy, which wakes up and raids
	 *  at once. The rest between raids is as always. By: "Boat" or "Balloon", and it gets enough of those (of VehicleLevel) and goes in them. */
	UFUNCTION(Exec) void ShamanRaidTest(int32 Fighters, const FString& By = TEXT(""), int32 VehicleLevel = 1);
	/** Testing: Warriors, Fire Warriors and Preachers of levels 1, 2 and 3 for Tribe, in rows beside the player's circle.
	 *  bFilm: takes a picture of them (Village_00.png) and quits. */
	UFUNCTION(Exec) void ShamanShowLevels(int32 Tribe = 0, bool bFilm = false);
	/** Testing: looks at the monument nearest to the player's circle, in RTS mode, with all the incense it holds.
	 *  bFilm: takes a picture (Village_00.png) and quits. */
	UFUNCTION(Exec) void ShamanShowMonument(bool bFilm = false);
	/** Testing: at the shore nearest to the player's circle, a full boat of level Mine for the player and an enemy one of level Theirs
	 *  out at sea (it only defends itself). The camera goes there. bFilm: they fight; takes a picture (Village_00.png) and quits. */
	/** Balloons of yours, level 1 to 3, near your circle: the first two in the air with a crew, the blimp on the ground. bFilm: takes a picture and quits. */
	UFUNCTION(Exec) void ShamanShowBalloons(bool bFilm = false);
	UFUNCTION(Exec) void ShamanShowBoats(int32 Mine = 3, int32 Theirs = 2, bool bFilm = false);
	/** Films that raid as the player sees it in RTS mode, with the HUD: a screenshot every EverySeconds of game time, looking at
	 *  what the raiders are after. The game ends after Shots of them. Tools/film_enemy_village.ps1 -Raid runs it. */
	UFUNCTION(Exec) void ShamanFilmRaid(float EverySeconds, int32 Shots, const FString& By = TEXT(""), int32 VehicleLevel = 1);
	/** Starts a level of the game from the beginning; 0 = back to the sandbox. */
	UFUNCTION(Exec) void ShamanLevel(int32 Number);
	/** Every working spell, fully charged; super spells as temporary charges. */
	void GiveAllSpells(AShamanCharacter* Shaman) const;

	FVector GetStartDirection() const { return StartDir; }
	FTransform GetPlayerSpawnTransform() const { return PlayerSpawn; }

protected:
	/** On a level: a copy of the game data with that level's tribes in it. */
	virtual void ResolveGameData() override;
	virtual void EnsureWorldGenerated() override;
	virtual void RegenerateWorld(int32 Seed) override;

	bool BuildPlanet();
	FVector FindStartDirection() const;
	/** Ground point at a tangent-plane offset (uu) from the start site. */
	FVector GroundAt(const FVector2D& OffsetFromStart, FVector* OutUp = nullptr) const;
	FTransform UnitSpawnAt(const FVector2D& OffsetFromStart, float HalfHeight) const;
	void SpawnPlanetContent();
	ABuildingActor* SpawnCircle(int32 Tribe, const FVector2D& Offset);
	/** Land around it, as near to EnemyDistance as it gets, at least Spacing from every settlement so far. */
	bool FindEnemySite(FVector2D& OutOffset, float Spacing = 0.f) const;
	void SpawnEnemyTribe(int32 Tribe);
	/** Shown when the game starts. */
	virtual FString GetWelcome() const;
	void SpawnResources();
	/** Orders and resources. After the units and tribes have begun play: that sets their defaults. */
	void SetUpTribes();
	void SpawnLightsIfMissing();
	FVector GetEditTarget() const;
	void ApplyDebugEdit(ETerrainOp Op, float Radius, float Strength, float TargetHeight);
	uint32 HashHeights(int32 Samples) const;
	void DrawPlanetDebug() const;
	void FilmVillageShot(int32 Shot, int32 Shots);
	void AimFilmCamera();
	void FilmRaidShot(int32 Shot, int32 Shots);
	/** A finished building of Tribe on the ground at Where. */
	ABuildingActor* PutBuilding(FName Id, int32 Tribe, const FVector& Where);

	TWeakObjectPtr<AActor> FilmEye;
	FTimerHandle FilmTimer, FilmShutter, RaidTestTimer;
	double FilmClock = 0.0;
	uint64 FilmFrame = 0;
	int32 FilmShot = 0;

	FVector StartDir = FVector::UpVector;
	FTransform PlayerSpawn;
	UPROPERTY(Transient) ABuildingActor* Circle = nullptr;
	/** Where the tribes' circles stand. */
	TArray<FVector> Settlements;
	/** Camps of Wildmen beside the enemies. */
	TArray<FVector> Camps;
	UPROPERTY(Transient) ASurfaceProbeActor* Probe = nullptr;
	UPROPERTY(Transient) APlanetWaterActor* Sea = nullptr;
	/** Turns the sun with the place looked at (Up there), so it always stands at SunElevation. */
	void UpdateSun(const FVector& Up);
	/** Degrees over the horizon. Low enough for slopes to throw shade. */
	float SunElevation = 38.f;
	FVector SunSide = FVector::ForwardVector;
	UPROPERTY(Transient) ADirectionalLight* Sun = nullptr;
	UPROPERTY(Transient) ADirectionalLight* FillLight = nullptr;
	FString BackendOption;

	// Rolling performance log
	double FpsWindowStart = 0.0;
	int32 FpsFrames = 0;
	float FpsWorstFrameMs = 0.f;
	float LastAvgFps = 0.f, LastWorstFrameMs = 0.f;

	// Benchmark state (one edit at a time so update timings do not overlap)
	int32 BenchRemaining = 0, BenchIndex = 0;
	bool bBenchWaiting = false;
	TArray<float> BenchApplyMs, BenchUpdateMs;
	FDelegateHandle BenchHandle;
};
