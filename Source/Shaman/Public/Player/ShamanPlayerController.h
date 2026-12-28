#pragma once
#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "Player/ShamanControlTypes.h"
#include "ShamanTypes.h"
#include "Buildings/ShamanConstructionSubsystem.h"
#include "ShamanPlayerController.generated.h"

class AShamanRTSCamera;
class AShamanUnitBase;
class AShamanGuardFlag;
class AResourceNode;
class AMonumentActor;
enum class EResourceType : uint8;
class ABuildingActor;
class AShamanSacredGround;
class UShamanSelectionComponent;
class UInputComponent;
class UEnhancedInputComponent;
class UInputMappingContext;

/**
 * Hybrid controls (RTS milestone, Stage A). The controller always possesses the player Shaman (so reincarnation,
 * spells, HUD and every system that asks "who is the player's pawn" are unchanged); the control mode only decides
 * the view target and which input layer is active:
 *   - RTS (default at start): view through AShamanRTSCamera; the IMC_RTS mapping context is active and IMC_Shaman is
 *     not, so the Shaman's own bindings (WASD, mouse look, cast, melee, interact) never fire. Mouse cursor shown.
 *   - Shaman: IMC_Shaman replaces IMC_RTS; the Shaman's Phase 1 bindings work exactly as before.
 * Enter (toggle) and F3 (debug overlay) are in IMC_Global, active in both modes (UShamanInputConfig, F3 milestone).
 * Keys held during a switch are flushed so nothing carries over.
 *
 * RTS keys: LMB click select / drag box (Shift adds), RMB command (ground: move there and hold; your Shaman, a guard
 * flag or one of your buildings: the selected Braves walk circles around it and guard it), G guard the Shaman,
 * P plant a guard flag under the cursor, Delete remove the flag under the cursor, Ctrl+RMB flags one after another:
 * patrol loop (finished when Ctrl is released), Ctrl+Alt+RMB ground points: patrol loop (up to 8 points),
 * Ctrl+Alt double right-click: guard that spot, LMB / RMB on the spell panel: select a spell / toggle its charging, WASD or arrows pan, Q/E rotate, middle-mouse drag orbit,
 * wheel zoom, F focus selection (or Shaman), Home focus Shaman, Backspace or Esc clear selection (Esc stops Play-in-Editor
 * before the game sees it, so use Backspace there), F3 debug.
 */
UCLASS()
class SHAMAN_API AShamanPlayerController : public APlayerController
{
	GENERATED_BODY()
public:
	AShamanPlayerController();

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Controls") EShamanControlMode StartMode = EShamanControlMode::RTS;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Controls") FShamanRTSCameraSettings CameraSettings;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Controls") FShamanSelectionSettings SelectionSettings;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Controls") TSubclassOf<AShamanRTSCamera> RTSCameraClass;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Controls") UShamanSelectionComponent* Selection;

	UFUNCTION(BlueprintCallable, Category="Controls") EShamanControlMode GetControlMode() const { return Mode; }
	UFUNCTION(BlueprintCallable, Category="Controls") void SetControlMode(EShamanControlMode NewMode);
	UFUNCTION(BlueprintCallable, Category="Controls") void ToggleControlMode();
	/** Binds the global and RTS Enhanced Input actions to this controller. Public for tests. */
	void BindControllerInput(UEnhancedInputComponent* Input);
	/** Mapping contexts the current mode wants active (applied to the local player when there is one). */
	const TArray<const UInputMappingContext*>& GetActiveInputContexts() const { return ActiveContexts; }
	/** Console: ShamanControlMode (toggle). */
	UFUNCTION(Exec) void ShamanControlMode();
	/** Console: ShamanSelectionDump - logs the player tribe, roster and screen candidates ([SelectDiag]). */
	UFUNCTION(Exec) void ShamanSelectionDump();

	AShamanRTSCamera* GetRTSCamera() const { return RTSCamera; }
	int32 GetPlayerTribe() const;
	/** Pushes the possessed Shaman's tribe into the selection once it is known (>= 0). */
	void RefreshPlayerTribe();

	// Camera actions (also used by tests).
	void PanCamera(float ForwardAxis, float RightAxis, float DeltaSeconds);
	void OrbitCamera(float YawDeg, float PitchDeltaDeg);
	void ZoomCamera(float Steps);
	void FocusCameraOnShaman();
	void FocusCameraOnSelection();

	// Selection gesture (screen pixels; also used by tests).
	void BeginSelectGesture(const FVector2D& ScreenPos);
	void UpdateSelectGesture(const FVector2D& ScreenPos);
	void EndSelectGesture(const FVector2D& ScreenPos, bool bAdditive);
	void CancelSelectGesture();
	bool IsDragSelecting() const { return bSelectPressed && bDragging; }
	void GetDragRect(FVector2D& OutA, FVector2D& OutB) const { OutA = DragStart; OutB = DragCurrent; }
	/** The player's selectable units projected to the screen (player tribe roster + Shaman; no world scan). */
	void GatherScreenCandidates(TArray<FShamanScreenCandidate>& Out) const;

	// RTS commands (also used by tests). Braves get a Task.MoveTo through their tribe's task book (Phase 2.2 executor)
	// and then hold that spot; the Shaman (player-possessed, no AI controller) walks a path steered here.
	/** Move the given units (the player's selectable units only) to Ground in formation. Returns how many got the order. */
	int32 CommandMove(const TArray<AShamanUnitBase*>& Units, const FVector& Ground);
	/** G (or RMB on the Shaman): the selected Braves walk circles around the player's Shaman, follow her and fight
	 *  enemies that come near her (GuardShaman order). The Shaman herself is never part of it. Returns how many. */
	int32 CommandGuardShaman(const TArray<AShamanUnitBase*>& Units);
	/** RMB on a guard flag or one of the player's buildings: circle and defend it (GuardTarget). Returns how many. */
	int32 CommandGuardTarget(const TArray<AShamanUnitBase*>& Units, AActor* Target);
	/** Ctrl+Alt double right-click: circle and defend a spot on the ground (GuardSpot). Returns how many. */
	int32 CommandGuardSpot(const TArray<AShamanUnitBase*>& Units, const FVector& Spot);
	/** Walk Points in a loop; each Brave starts at the point nearest to it. Returns how many. */
	int32 CommandPatrol(const TArray<AShamanUnitBase*>& Units, const TArray<FVector>& Points);
	/** RMB on a tree, stone outcrop, ore deposit or berry bush (Slice 3): each selected Brave gets a Task.Gather.* for
	 *  that node and keeps gathering (nearby nodes of the same kind once it runs out) until given another order.
	 *  Other unit types (Warriors, the Shaman) are skipped. Returns how many Braves got the order. */
	int32 CommandGather(const TArray<AShamanUnitBase*>& Units, AResourceNode* Node);
	/** RMB on a monument, or on the incense around it: the Braves gather that, and wait there for more once it is gone. */
	int32 CommandGatherIncense(const TArray<AShamanUnitBase*>& Units, AMonumentActor* Monument);
	/** RMB on a monument that has something for the Shaman: if she is among Units, she walks there and worships it. */
	bool CommandWorship(const TArray<AShamanUnitBase*>& Units, AMonumentActor* Monument);

	/** Patrol route being built with Ctrl(+Alt)+RMB: adds a point and re-issues the patrol to Units. Returns false when
	 *  the route is full (MaxPatrolPoints). The route closes when Ctrl is released (or CloseRoute). */
	bool AddRoutePoint(const TArray<AShamanUnitBase*>& Units, const FVector& Point);
	void CloseRoute();
	bool IsRouteOpen() const { return bRouteOpen; }
	const TArray<FVector>& GetRoutePoints() const { return RoutePoints; }
	/** Ctrl+Alt+RMB at Point (screen position ScreenPos, time Now): a route point, or a spot guard on a double-click. */
	void HandleGroundRouteClick(const TArray<AShamanUnitBase*>& Units, const FVector& Point, const FVector2D& ScreenPos, double Now);

	// Guard flags (the player's tribe). Free to place; at most MaxGuardFlags.
	AShamanGuardFlag* PlaceGuardFlag(const FVector& Ground);
	bool RemoveGuardFlag(AShamanGuardFlag* Flag);
	TArray<AShamanGuardFlag*> GetGuardFlags() const;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Controls") int32 MaxGuardFlags = 32;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Controls") int32 MaxPatrolPoints = 8;
	bool IsShamanMoving() const { return ShamanPath.Num() > 0; }
	void StopShamanMove(const TCHAR* Why);
	/** Last command marker (HUD feedback): false when none. */
	bool GetLastCommand(FVector& OutLocation, float& OutAge, bool& bOutGuard) const;

	// ---- Construction (Slice 3 milestone 3.2) ----------------------------------------------------------------------
	// B starts placing the first buildable building, B again switches to the next one; LMB places it (Shift+LMB keeps
	// placing), RMB or Backspace stops placing. RMB on one of your sites / damaged buildings: the selected Braves build /
	// repair it. Delete over one of your sites cancels it (its delivered materials go back to the stockpile).
	void CyclePlacement();
	/** Starts placing this building (the panel). Again with the same one: stops. */
	void BeginPlacement(FName BuildingId);
	/** The player's tribe hasn't unlocked it on this level. */
	bool IsBuildingLocked(FName BuildingId) const;
	/** Selects every unit of that kind (or adds them). Returns how many. */
	int32 SelectRole(EUnitRole Kind, bool bAdditive);
	void CancelPlacement();
	bool IsPlacing() const { return !PlacingId.IsNone(); }
	FName GetPlacingId() const { return PlacingId; }
	/** Placement check under the cursor, refreshed every frame while placing (HUD preview). */
	const FPlacementCheck& GetPlacementPreview() const { return PlacementPreview; }
	/** Places the current building at Ground. The selected Braves build it; with none selected, idle Braves are sent
	 *  (FConstructionConfig::AutoBuildersPerSite). Returns the site, or null if it can't go there. */
	ABuildingActor* CommandPlaceBuilding(const FVector& Ground, const TArray<AShamanUnitBase*>& Units);
	/** The selected Braves build (site) or repair (damaged) Building. Returns how many. */
	int32 CommandBuild(const TArray<AShamanUnitBase*>& Units, ABuildingActor* Building);
	/** The selected Braves go to train at Building (3.3, one at a time inside). Returns how many; 0 if none are Braves. */
	int32 CommandTrain(const TArray<AShamanUnitBase*>& Units, ABuildingActor* Building);
	/** The selected Braves go to live in House, as far as there is room (population growth). Returns how many. */
	int32 CommandLiveIn(const TArray<AShamanUnitBase*>& Units, ABuildingActor* House);
	/** RMB on an enemy building: the selected followers go and destroy it (the Shaman attacks for herself). 0 = it can't be harmed. */
	int32 CommandPray(const TArray<AShamanUnitBase*>& Units, AShamanSacredGround* Ground);
	int32 CommandAttack(const TArray<AShamanUnitBase*>& Units, ABuildingActor* Building);
	/** RMB on one of the player's guard towers: one unit climbs it (the Shaman if she is selected, else the nearest); the other
	 *  Braves repair it if it is damaged, and everybody else guards it. Returns how many got an order. */
	int32 CommandManTower(const TArray<AShamanUnitBase*>& Units, ABuildingActor* InTower);
	// Boats. Those aboard steer it: a move over water sails there, any order on land sails to the shore nearest to it, and they get
	// off there and do it.
	/** V over a hut that builds boats: orders one. Braves among Units go to work on it. */
	bool CommandVehicle(const TArray<AShamanUnitBase*>& Units, ABuildingActor* Building);
	/** RMB on an own or empty boat: Units go aboard, she first, as many as fit. One of the tribe's own out at sea comes for them;
	 *  from another boat they take an empty one. Returns how many got the order. */
	int32 CommandBoard(const TArray<AShamanUnitBase*>& Units, class AShamanVehicle* Boat);
	/** The balloons of Units fly there and stay in the air, with everybody aboard. How many go. */
	int32 CommandHover(const TArray<AShamanUnitBase*>& Units, const FVector& Where);
	/** RMB on an enemy's boat: the boats that Units are in ram it, else board it, else follow it and throw. bBoard (Shift): board
	 *  rather than ram. Returns how many boats go. */
	int32 CommandAttackVehicle(const TArray<AShamanUnitBase*>& Units, class AShamanVehicle* Enemy, bool bBoard);
	/** The boats that Units are in set sail for Where. Returns how many. */
	int32 SailWith(const TArray<AShamanUnitBase*>& Units, const FVector& Where);
	/** The boat under the mouse in RTS mode. */
	class AShamanVehicle* GetHoveredVehicle() const;
	/** Space: only the Shaman is selected. Again within a moment: the camera goes to her too. */
	void SelectShaman();

	// ---- Casting in RTS mode ----------------------------------------------------------------------------------------------
	// LMB on a ready spell in the panel arms it; LMB on the ground (or a unit) then casts it from where the Shaman stands.
	// Shift keeps it armed for another cast. Spells cast along a line: press where it starts, drag, let go. RMB, Backspace or
	// Esc puts it away.
	bool ArmSpell(FName SpellId);
	void DisarmSpell();
	bool IsCastingSpell() const { return !ArmedSpell.IsNone(); }
	FName GetArmedSpell() const { return ArmedSpell; }
	/** LMB down with an armed spell, at this spot. True if a spell was cast (never for a line: that happens on release). */
	bool PressSpell(const FVector& Where, bool bKeepArmed);
	/** LMB up while dragging a line toward this spot. */
	bool ReleaseSpell(const FVector& Where, bool bKeepArmed);
	/** Where an armed spell would land now: the spot, or for spells aimed at units the unit, under the cursor. */
	bool GetCastCursor(FVector& Out) const { Out = CastCursor; return bCastCursor; }
	/** Planets: false for points on the far side of the globe from the camera (not visible, not pickable). */
	bool IsOnVisibleSide(const FVector& WorldLocation) const;
	/** Everybody who lives in House comes out, is selected and waits for orders. Returns how many. */
	int32 CommandCallOut(ABuildingActor* House);
	/** Orders the next level of Building and sends the Braves among Units to it; idle ones nearby come by themselves. Again, once
	 *  it is ordered: more Braves. False when there is no level to order. */
	bool CommandUpgrade(const TArray<AShamanUnitBase*>& Units, ABuildingActor* Building);
	/** The player's own building the mouse is on in RTS mode. */
	ABuildingActor* GetHoveredBuilding() const;
	/** The monument under the mouse in RTS mode. */
	AMonumentActor* GetHoveredMonument() const;
	/** Cancels one of the player's sites (refunds delivered materials). */
	bool CancelOwnSite(ABuildingActor* Site);

protected:
	virtual void SetupInputComponent() override;
	virtual void OnPossess(APawn* InPawn) override;
	virtual void PlayerTick(float DeltaTime) override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

	/** bFromPossess: re-applied right after (re)possession - instant, no key flush, camera kept where it is. */
	void ApplyControlMode(bool bFirstTime, bool bFromPossess = false);
	/** Returns true when a new camera was spawned (it then needs PlaceCameraAtStart). */
	bool EnsureRTSCamera();
	void PlaceCameraAtStart();
	void UpdateRTSInput(float DeltaTime);
	/** Swaps the local player's mapping contexts to match Mode. */
	void ApplyInputContexts();

	// Input handlers
	void OnToggleModePressed();
	void OnSelectPressed();
	/** RTS: LMB on the side panel: its tabs, the Shaman, a kind of unit, a building to place or a spell to cast. True when
	 *  the panel took the click. */
	bool HandlePanelClick(const FVector2D& ScreenPos);
	/** RTS: RMB on a spell in the side panel switches its charging on or off. True when the panel took the click. */
	bool HandlePanelRightClick(const FVector2D& ScreenPos);
	void OnSelectReleased();
	void OnCommandPressed();
	void OnGuardShamanPressed();
	void OnPlaceFlagPressed();
	void OnRemoveFlagPressed();
	void OnBuildPressed();
	void OnCallOutPressed();
	void OnUpgradePressed();
	void OnVehiclePressed();
	class AShamanVehicle* PickVehicle(const FVector2D& ScreenPos) const;
	void UpdatePlacementPreview();
	/** The player's guard flag under a screen position (screen-space pick on the pole: easy to hit). */
	AShamanGuardFlag* PickGuardFlag(const FVector2D& ScreenPos) const;
	/** One of the player's buildings under a screen position (Visibility trace). */
	AActor* PickOwnBuilding(const FVector2D& ScreenPos) const;
	/** The building under the cursor, whoever owns it. */
	AShamanSacredGround* PickSacredGround(const FVector2D& ScreenPos) const;
	ABuildingActor* PickBuilding(const FVector2D& ScreenPos) const;
	/** A resource node under a screen position (Visibility trace). */
	AResourceNode* PickResourceNode(const FVector2D& ScreenPos) const;
	AMonumentActor* PickMonument(const FVector2D& ScreenPos) const;
	/** Task.Gather.* for the Braves among Units, at Target. */
	int32 OrderGather(const TArray<AShamanUnitBase*>& Units, EResourceType Type, AActor* Target);
	/** Selectable, non-Shaman units of the player's tribe, task cancelled (a player order replaces it). */
	TArray<AShamanUnitBase*> TakeBravesForOrder(const TArray<AShamanUnitBase*>& Units);
	/** Gives Braves a guard order with evenly spread slots (ordered by their angle around the centre: no crossing). */
	int32 IssueGuard(const TArray<AShamanUnitBase*>& Braves, EFollowerOrder Kind, AActor* Target, const FVector& Centre, float BaseRadius);
	void MarkCommand(const FVector& Where, bool bGuard);
	/** Ground point under a screen position (terrain / static world; planets fall back to the sphere). */
	bool GetGroundUnderScreen(const FVector2D& ScreenPos, FVector& OutGround) const;
	void StartShamanMove(const FVector& Goal);
	void UpdateShamanMove();
	void OnOrbitPressed();
	void OnOrbitReleased();
	void OnZoomIn();
	void OnZoomOut();
	/** The wheel: over the round map it zooms that. */
	void ZoomMapOrCamera(int32 Steps);
	void OnFocusSelection();
	void OnFocusShaman();
	void OnClearSelection();
	void OnToggleDebug();

	UPROPERTY(Transient) AShamanRTSCamera* RTSCamera = nullptr;

	EShamanControlMode Mode = EShamanControlMode::RTS;
	bool bModeInitialized = false;
	TArray<const UInputMappingContext*> ActiveContexts; // owned by the rooted UShamanInputConfig
	bool FindCastPoint(FName SpellId, const FVector2D& ScreenPos, FVector& Out) const;
	FName ArmedSpell;
	FVector CastCursor = FVector::ZeroVector;
	bool bCastCursor = false;
	double LastSelectShamanTime = -10.0;
	TWeakObjectPtr<AActor> ShamanBoatGoal; // likewise, to get on
	bool bShamanGoesAshore = false;        // aboard: gets off at the shore and walks to ShamanMoveGoal
	TWeakObjectPtr<ABuildingActor> ShamanTowerGoal; // she is on her way up there
	TWeakObjectPtr<AMonumentActor> ShamanWorshipGoal; // likewise, to worship it
	bool bSelectPressed = false;
	bool bDragging = false;
	bool bOrbiting = false;
	FVector2D DragStart = FVector2D::ZeroVector;
	FVector2D DragCurrent = FVector2D::ZeroVector;
	FVector2D LastMouse = FVector2D::ZeroVector;

	// Shaman move command (RTS): waypoints steered in PlayerTick.
	TArray<FVector> ShamanPath;
	int32 ShamanPathIndex = 0;
	FVector ShamanMoveGoal = FVector::ZeroVector;
	uint32 ShamanPathRevision = 0;   // of the ground the path was found on (planets)
	double ShamanPathTime = 0.0;
	float ShamanBestDistance = 0.f;
	double ShamanLastProgressTime = 0.0;
	// HUD marker
	FVector LastCommandLocation = FVector::ZeroVector;
	double LastCommandTime = -1.0;
	bool bLastCommandGuard = false;

	// Patrol route builder (Ctrl / Ctrl+Alt + RMB)
	TArray<FVector> RoutePoints;
	bool bRouteOpen = false;
	double LastGroundRouteClickTime = -1.0;
	FVector2D LastGroundRouteClickPos = FVector2D::ZeroVector;
	TArray<TWeakObjectPtr<AShamanGuardFlag>> GuardFlags;

	// Building placement (3.2)
	FName PlacingId;
	FPlacementCheck PlacementPreview;
	/** The white (red: not here) footprint under the cursor while placing. */
	UPROPERTY(Transient) TObjectPtr<AActor> PlacementMarker;
	void ShowPlacementMarker(bool bShow);
	/** Which way a building placed now would face. */
	float GetPlacementYaw() const;
};
