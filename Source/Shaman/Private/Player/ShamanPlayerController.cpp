#include "Player/ShamanPlayerController.h"
#include "Vehicles/ShamanVehicle.h"
#include "Buildings/ShamanTrainingSubsystem.h"
#include "Player/ShamanRTSCamera.h"
#include "Player/ShamanSelectionComponent.h"
#include "Characters/ShamanUnitBase.h"
#include "Tribes/TribeSubsystem.h"
#include "Tribes/ShamanPopulationSubsystem.h"
#include "Terrain/ShamanSpace.h"
#include "Terrain/PlanetFrame.h"
#include "Camera/PlayerCameraManager.h"
#include "Core/ShamanTargetRules.h"
#include "Core/ShamanDebug.h"
#include "Core/ShamanLog.h"
#include "Components/CapsuleComponent.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "InputMappingContext.h"
#include "Engine/LocalPlayer.h"
#include "Player/ShamanInputConfig.h"
#include "Engine/World.h"
#include "InputCoreTypes.h"
#include "HAL/IConsoleManager.h"
#include "UI/ShamanHUD.h"
#include "Characters/ShamanCharacter.h"
#include "SpellComponent.h"
#include "SpellEffectDispatcherComponent.h"
#include "SpellEffect.h"
#include "EngineUtils.h"
#include "ShamanTypes.h"
#include "TribeComponent.h"
#include "TribeMemberComponent.h"
#include "Tribes/TribeTaskTypes.h"
#include "GameplayTagContainer.h"
#include "Terrain/ShamanTerrainSubsystem.h"
#include "Navigation/ShamanSurfaceNavigation.h"
#include "NavigationSystem.h"
#include "NavigationPath.h"
#include "CollisionQueryParams.h"
#include "Characters/ShamanGuardRules.h"
#include "World/ShamanGuardFlag.h"
#include "Buildings/BuildingActor.h"
#include "Game/ShamanGameData.h"
#include "World/ResourceNode.h"
#include "MonumentActor.h"
#include "World/ShamanSacredGround.h"
#include "ProceduralMeshComponent.h"
#include "Tribes/TribeEconomy.h"

static TAutoConsoleVariable<int32> CVarShamanDebugSelection(
	TEXT("shaman.DebugSelection"), 0,
	TEXT("1: log every RTS selection step (LMB press/release, mouse position, candidates, projection, pick result)."),
	ECVF_Default);

static bool SelectionDiagnostics() { return CVarShamanDebugSelection.GetValueOnGameThread() != 0; }

static const TCHAR* OrderName(EFollowerOrder O)
{
	switch (O)
	{
	case EFollowerOrder::FollowShaman: return TEXT("FollowShaman");
	case EFollowerOrder::HoldPosition: return TEXT("HoldPosition");
	case EFollowerOrder::GuardHome:    return TEXT("GuardHome");
	case EFollowerOrder::GuardShaman:  return TEXT("GuardShaman");
	case EFollowerOrder::GuardTarget:  return TEXT("GuardTarget");
	case EFollowerOrder::GuardSpot:    return TEXT("GuardSpot");
	case EFollowerOrder::Patrol:       return TEXT("Patrol");
	case EFollowerOrder::AttackTarget: return TEXT("AttackTarget");
	case EFollowerOrder::ManTower: return TEXT("ManTower");
	case EFollowerOrder::BoardVehicle: return TEXT("BoardVehicle");
	default:                           return TEXT("Wander");
	}
}

AShamanPlayerController::AShamanPlayerController()
{
	Selection = CreateDefaultSubobject<UShamanSelectionComponent>(TEXT("Selection"));
	RTSCameraClass = AShamanRTSCamera::StaticClass();
	bShowMouseCursor = false;
}

int32 AShamanPlayerController::GetPlayerTribe() const
{
	// The pawn's tribe is only valid after its BeginPlay (AShamanUnitBase::ApplyIdentity). In PIE the player is
	// possessed before world BeginPlay, so a negative id here means "not known yet", not "no tribe".
	if (const APawn* P = GetPawn())
	{
		const int32 T = FShamanTargetRules::GetTribeOf(P);
		if (T >= 0) return T;
	}
	return Selection ? Selection->GetPlayerTribe() : 0;
}

void AShamanPlayerController::RefreshPlayerTribe()
{
	if (!Selection) return;
	const int32 T = GetPlayerTribe();
	if (T < 0 || T == Selection->GetPlayerTribe()) return;
	UE_LOG(LogShaman, Log, TEXT("[Select] player tribe %d -> %d"), Selection->GetPlayerTribe(), T);
	Selection->SetPlayerTribe(T);
}

// ---- Input layers ------------------------------------------------------------------------------------------------------

void AShamanPlayerController::SetupInputComponent()
{
	Super::SetupInputComponent();
	if (UEnhancedInputComponent* EI = Cast<UEnhancedInputComponent>(InputComponent)) BindControllerInput(EI);
	else UE_LOG(LogShaman, Error, TEXT("[Input] the controller input component is not an EnhancedInputComponent: set DefaultInputComponentClass in DefaultInput.ini"));
	ApplyInputContexts(); // the local player exists now (SetupInputComponent runs from InitInputSystem)
}

void AShamanPlayerController::BindControllerInput(UEnhancedInputComponent* Input)
{
	// F3: the UE4 controller layer + RTS layer, 1:1. Pressed = Started, released = Completed. The mapping contexts
	// decide which of these can fire: IMC_Global always, IMC_RTS only in RTS mode.
	const UShamanInputConfig* In = UShamanInputConfig::Get();
	Input->BindAction(In->ToggleMode, ETriggerEvent::Started, this, &AShamanPlayerController::OnToggleModePressed);
	Input->BindAction(In->ToggleDebug, ETriggerEvent::Started, this, &AShamanPlayerController::OnToggleDebug);
	Input->BindAction(In->RTSSelect, ETriggerEvent::Started, this, &AShamanPlayerController::OnSelectPressed);
	Input->BindAction(In->RTSSelect, ETriggerEvent::Completed, this, &AShamanPlayerController::OnSelectReleased);
	Input->BindAction(In->RTSCommand, ETriggerEvent::Started, this, &AShamanPlayerController::OnCommandPressed);
	Input->BindAction(In->RTSSelectShaman, ETriggerEvent::Started, this, &AShamanPlayerController::SelectShaman);
	Input->BindAction(In->RTSGuardShaman, ETriggerEvent::Started, this, &AShamanPlayerController::OnGuardShamanPressed);
	Input->BindAction(In->RTSPlaceFlag, ETriggerEvent::Started, this, &AShamanPlayerController::OnPlaceFlagPressed);
	Input->BindAction(In->RTSRemoveFlag, ETriggerEvent::Started, this, &AShamanPlayerController::OnRemoveFlagPressed);
	Input->BindAction(In->RTSBuild, ETriggerEvent::Started, this, &AShamanPlayerController::OnBuildPressed);
	Input->BindAction(In->RTSUpgrade, ETriggerEvent::Started, this, &AShamanPlayerController::OnUpgradePressed);
	Input->BindAction(In->RTSVehicle, ETriggerEvent::Started, this, &AShamanPlayerController::OnVehiclePressed);
	Input->BindAction(In->RTSCallOut, ETriggerEvent::Started, this, &AShamanPlayerController::OnCallOutPressed);
	Input->BindAction(In->RTSOrbit, ETriggerEvent::Started, this, &AShamanPlayerController::OnOrbitPressed);
	Input->BindAction(In->RTSOrbit, ETriggerEvent::Completed, this, &AShamanPlayerController::OnOrbitReleased);
	Input->BindAction(In->RTSZoomIn, ETriggerEvent::Started, this, &AShamanPlayerController::OnZoomIn);
	Input->BindAction(In->RTSZoomOut, ETriggerEvent::Started, this, &AShamanPlayerController::OnZoomOut);
	Input->BindAction(In->RTSFocusSelection, ETriggerEvent::Started, this, &AShamanPlayerController::OnFocusSelection);
	Input->BindAction(In->RTSFocusShaman, ETriggerEvent::Started, this, &AShamanPlayerController::OnFocusShaman);
	Input->BindAction(In->RTSClearSelection, ETriggerEvent::Started, this, &AShamanPlayerController::OnClearSelection);
	Input->BindActionValue(In->RTSPan);    // read every frame in UpdateRTSInput
	Input->BindActionValue(In->RTSRotate);
}

void AShamanPlayerController::ApplyInputContexts()
{
	const UShamanInputConfig* In = UShamanInputConfig::Get();
	TArray<const UInputMappingContext*> Wanted;
	In->GetContextsForMode(Mode, Wanted);
	ActiveContexts = Wanted;

	const ULocalPlayer* LP = GetLocalPlayer();
	UEnhancedInputLocalPlayerSubsystem* Sub = LP ? LP->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>() : nullptr;
	if (!Sub) return; // tests and not-yet-initialised controllers: ActiveContexts still records the intent
	for (const UInputMappingContext* Ctx : { In->GlobalContext.Get(), In->ShamanContext.Get(), In->RTSContext.Get() })
		if (!Wanted.Contains(Ctx) && Sub->HasMappingContext(Ctx)) Sub->RemoveMappingContext(Ctx);
	for (int32 i = 0; i < Wanted.Num(); ++i)
		if (!Sub->HasMappingContext(Wanted[i])) Sub->AddMappingContext(Wanted[i], Wanted.Num() - i); // first = highest
}

void AShamanPlayerController::ApplyControlMode(bool bFirstTime, bool bFromPossess)
{
	CancelSelectGesture();
	bOrbiting = false;
	DisarmSpell();
	if (Mode != EShamanControlMode::RTS) CancelPlacement(); // placement is an RTS tool
	if (!bFirstTime && !bFromPossess && PlayerInput) FlushPressedKeys(); // nothing held during a switch carries over
	const float Blend = (bFirstTime || bFromPossess) ? 0.f : CameraSettings.ModeBlendTime;
	ApplyInputContexts(); // IMC_RTS or IMC_Shaman (+ IMC_Global)

	if (Mode == EShamanControlMode::RTS)
	{
		const bool bNewCamera = EnsureRTSCamera();
		if (bNewCamera || bFirstTime) PlaceCameraAtStart();
		else if (!bFromPossess) FocusCameraOnShaman();
		RTSCamera->SetActorTickEnabled(true);
		SetViewTargetWithBlend(RTSCamera, Blend);

		bShowMouseCursor = true;
		if (GetLocalPlayer())
		{
			FInputModeGameAndUI InputMode;
			InputMode.SetHideCursorDuringCapture(false);
			InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
			SetInputMode(InputMode);
		}
	}
	else
	{
		StopShamanMove(TEXT("player took direct control")); // WASD drives the Shaman now
		CloseRoute();
		if (RTSCamera) RTSCamera->SetActorTickEnabled(false);
		if (APawn* P = GetPawn()) SetViewTargetWithBlend(P, Blend);
		bShowMouseCursor = false;
		if (GetLocalPlayer()) SetInputMode(FInputModeGameOnly());
	}
	UE_LOG(LogShaman, Log, TEXT("[Control] %s MODE%s"), Mode == EShamanControlMode::RTS ? TEXT("RTS") : TEXT("SHAMAN"),
		bFirstTime ? TEXT(" (start)") : TEXT(""));
}

void AShamanPlayerController::OnPossess(APawn* InPawn)
{
	Super::OnPossess(InPawn); // may reset the view target to the pawn: the mode is re-applied right after
	RefreshPlayerTribe(); // ignored while the pawn has not begun play yet (tribe unknown); PlayerTick retries

	const bool bFirst = !bModeInitialized;
	if (bFirst) { Mode = StartMode; bModeInitialized = true; }
	ApplyControlMode(bFirst, /*bFromPossess*/ true);
}

void AShamanPlayerController::SetControlMode(EShamanControlMode NewMode)
{
	if (bModeInitialized && NewMode == Mode) return;
	Mode = NewMode;
	const bool bFirst = !bModeInitialized;
	bModeInitialized = true;
	ApplyControlMode(bFirst);
}

void AShamanPlayerController::ToggleControlMode()
{
	SetControlMode(Mode == EShamanControlMode::RTS ? EShamanControlMode::Shaman : EShamanControlMode::RTS);
}

void AShamanPlayerController::ShamanControlMode() { ToggleControlMode(); }

void AShamanPlayerController::EndPlay(const EEndPlayReason::Type Reason)
{
	if (RTSCamera && Reason == EEndPlayReason::Destroyed) RTSCamera->Destroy(); // world teardown cleans it up otherwise
	RTSCamera = nullptr;
	Super::EndPlay(Reason);
}

// ---- Camera ------------------------------------------------------------------------------------------------------------

bool AShamanPlayerController::EnsureRTSCamera()
{
	if (RTSCamera && !RTSCamera->IsPendingKillPending()) return false;
	FActorSpawnParameters P;
	P.Owner = this;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	const FVector Where = GetPawn() ? GetPawn()->GetActorLocation() : FVector::ZeroVector;
	UClass* Cls = RTSCameraClass ? RTSCameraClass.Get() : AShamanRTSCamera::StaticClass();
	RTSCamera = GetWorld()->SpawnActor<AShamanRTSCamera>(Cls, FTransform(Where), P);
	if (RTSCamera) RTSCamera->Settings = CameraSettings;
	return RTSCamera != nullptr;
}

bool AShamanPlayerController::IsOnVisibleSide(const FVector& WorldLocation) const
{
	FPlanetFrame Planet;
	if (!PlayerCameraManager || !FShamanSpace::GetPlanet(this, Planet)) return true;
	return FVector::DotProduct(Planet.GetUp(WorldLocation), PlayerCameraManager->GetCameraLocation() - WorldLocation) >= 0.f;
}

void AShamanPlayerController::PlaceCameraAtStart()
{
	if (!RTSCamera) return;
	const APawn* S = GetPawn();
	const FVector ShamanAt = S ? S->GetActorLocation() : FVector::ZeroVector;
	FVector Anchor = ShamanAt;
	if (const UTribeSubsystem* Tribes = GetWorld()->GetSubsystem<UTribeSubsystem>()) Tribes->GetSettlementAnchor(GetPlayerTribe(), Anchor);
	// Look from behind the settlement toward the Shaman so both are in view.
	FVector Heading = FShamanSpace::HorizontalDirection(this, Anchor, ShamanAt);
	if (Heading.IsNearlyZero() && S) Heading = FShamanSpace::HorizontalNormal(this, ShamanAt, S->GetActorForwardVector());
	RTSCamera->InitializeView(Anchor, Heading);
}

void AShamanPlayerController::PanCamera(float ForwardAxis, float RightAxis, float DeltaSeconds)
{
	if (RTSCamera) RTSCamera->Pan(ForwardAxis, RightAxis, DeltaSeconds);
}

void AShamanPlayerController::OrbitCamera(float YawDeg, float PitchDeltaDeg)
{
	if (RTSCamera) RTSCamera->Orbit(YawDeg, PitchDeltaDeg);
}

void AShamanPlayerController::ZoomCamera(float Steps)
{
	if (RTSCamera) RTSCamera->Zoom(Steps);
}

void AShamanPlayerController::FocusCameraOnShaman()
{
	if (RTSCamera && GetPawn()) RTSCamera->FocusOn(GetPawn()->GetActorLocation());
}

void AShamanPlayerController::FocusCameraOnSelection()
{
	const TArray<AShamanUnitBase*> Units = Selection ? Selection->GetSelectedUnits() : TArray<AShamanUnitBase*>();
	if (!RTSCamera || Units.Num() == 0) { FocusCameraOnShaman(); return; }
	FVector Sum = FVector::ZeroVector;
	for (const AShamanUnitBase* U : Units) Sum += U->GetActorLocation();
	RTSCamera->FocusOn(Sum / Units.Num()); // projected back onto the ground (planets included)
}

void AShamanPlayerController::PlayerTick(float DeltaTime)
{
	Super::PlayerTick(DeltaTime);
	RefreshPlayerTribe(); // cheap; also follows a tribe change of the possessed Shaman
	UpdateShamanMove();
	// A patrol route is built while Ctrl is held; releasing it finishes the route.
	if (bRouteOpen && !IsInputKeyDown(EKeys::LeftControl) && !IsInputKeyDown(EKeys::RightControl)) CloseRoute();
	if (Mode == EShamanControlMode::RTS && RTSCamera) UpdateRTSInput(DeltaTime);
	if (IsPlacing()) UpdatePlacementPreview();
	bCastCursor = false;
	if (IsCastingSpell())
	{
		const AShamanCharacter* S = Cast<AShamanCharacter>(GetPawn());
		float X = 0.f, Y = 0.f;
		if (!S || !S->IsAlive() || !S->Spells->KnownSpellIds.Contains(ArmedSpell)) DisarmSpell(); // dead, or it was the last charge
		else bCastCursor = GetMousePosition(X, Y) && FindCastPoint(ArmedSpell, FVector2D(X, Y), CastCursor);
	}
}

void AShamanPlayerController::UpdateRTSInput(float DeltaTime)
{
	// IA_RTS_Pan (WASD / arrows) and IA_RTS_Rotate (Q/E) are value-bound: zero when not held or not in IMC_RTS.
	const UShamanInputConfig* In = UShamanInputConfig::Get();
	const UEnhancedInputComponent* EI = Cast<UEnhancedInputComponent>(InputComponent);
	const FVector2D PanInput = EI ? EI->GetBoundActionValue(In->RTSPan).Get<FVector2D>() : FVector2D::ZeroVector;
	const float RotateInput = EI ? EI->GetBoundActionValue(In->RTSRotate).Get<float>() : 0.f;
	float Fwd = FMath::Clamp((float)PanInput.Y, -1.f, 1.f);
	float Right = FMath::Clamp((float)PanInput.X, -1.f, 1.f);

	float MX = 0.f, MY = 0.f;
	const bool bMouse = GetMousePosition(MX, MY);
	const FVector2D Mouse(MX, MY);
	if (bMouse && CameraSettings.bEdgePan && !bSelectPressed)
	{
		int32 VX = 0, VY = 0;
		GetViewportSize(VX, VY);
		const float M = CameraSettings.EdgePanMarginPx;
		if (VX > 0 && VY > 0)
		{
			if (MX <= M) Right -= 1.f; else if (MX >= VX - M) Right += 1.f;
			if (MY <= M) Fwd += 1.f; else if (MY >= VY - M) Fwd -= 1.f;
		}
	}
	PanCamera(FMath::Clamp(Fwd, -1.f, 1.f), FMath::Clamp(Right, -1.f, 1.f), DeltaTime);

	const float Yaw = FMath::Clamp(RotateInput, -1.f, 1.f);
	if (Yaw != 0.f) OrbitCamera(Yaw * CameraSettings.RotateSpeed * DeltaTime, 0.f);
	if (bOrbiting && bMouse)
	{
		const FVector2D D = Mouse - LastMouse;
		if (!D.IsNearlyZero()) OrbitCamera(D.X * CameraSettings.MouseOrbitSpeed, D.Y * CameraSettings.MouseOrbitSpeed);
	}
	if (bSelectPressed && bMouse) UpdateSelectGesture(Mouse);
	if (bMouse) LastMouse = Mouse;
}

// ---- Selection gesture -------------------------------------------------------------------------------------------------

void AShamanPlayerController::BeginSelectGesture(const FVector2D& ScreenPos)
{
	bSelectPressed = true;
	bDragging = false;
	DragStart = DragCurrent = ScreenPos;
}

void AShamanPlayerController::UpdateSelectGesture(const FVector2D& ScreenPos)
{
	if (!bSelectPressed) return;
	DragCurrent = ScreenPos;
	if (!bDragging && FShamanSelectionRules::IsDrag(DragStart, ScreenPos, SelectionSettings.DragThresholdPx)) bDragging = true;
}

void AShamanPlayerController::CancelSelectGesture()
{
	bSelectPressed = false;
	bDragging = false;
}

void AShamanPlayerController::EndSelectGesture(const FVector2D& ScreenPos, bool bAdditive)
{
	if (!bSelectPressed || !Selection)
	{
		if (SelectionDiagnostics()) { UE_LOG(LogShaman, Log, TEXT("[SelectDiag] release ignored: no press recorded (pressed=%d)"), bSelectPressed ? 1 : 0); }
		return;
	}
	RefreshPlayerTribe();
	DragCurrent = ScreenPos;
	const bool bWasDrag = bDragging || FShamanSelectionRules::IsDrag(DragStart, ScreenPos, SelectionSettings.DragThresholdPx);
	CancelSelectGesture();

	TArray<FShamanScreenCandidate> Candidates;
	GatherScreenCandidates(Candidates);
	if (SelectionDiagnostics())
	{
		int32 OnScreen = 0;
		for (const FShamanScreenCandidate& C : Candidates) OnScreen += C.bOnScreen ? 1 : 0;
		UE_LOG(LogShaman, Log, TEXT("[SelectDiag] release at (%.0f,%.0f) start (%.0f,%.0f) %s: controller tribe %d, selection tribe %d, %d candidate(s), %d on screen"),
			ScreenPos.X, ScreenPos.Y, DragStart.X, DragStart.Y, bWasDrag ? TEXT("DRAG") : TEXT("CLICK"), GetPlayerTribe(),
			Selection->GetPlayerTribe(), Candidates.Num(), OnScreen);
	}
	if (bWasDrag)
	{
		// A drag only ever selects: never a command, cast or interaction.
		TArray<int32> Hits;
		FShamanSelectionRules::BoxSelect(Candidates, DragStart, ScreenPos, Hits);
		TArray<AShamanUnitBase*> Units;
		for (int32 I : Hits) if (AShamanUnitBase* U = Candidates[I].Unit.Get()) Units.Add(U);
		Selection->SelectUnits(Units, bAdditive);
		return;
	}
	const int32 Hit = FShamanSelectionRules::PickClosest(Candidates, ScreenPos, SelectionSettings.PickRadiusPx);
	if (SelectionDiagnostics())
	{
		float BestD = -1.f; FString BestName = TEXT("none");
		for (const FShamanScreenCandidate& C : Candidates)
		{
			if (!C.bOnScreen || !C.Unit.IsValid()) continue;
			const float D = FShamanSelectionRules::DistanceToSegment(ScreenPos, C.Feet, C.Head);
			if (BestD < 0.f || D < BestD) { BestD = D; BestName = C.Unit->GetName(); }
		}
		UE_LOG(LogShaman, Log, TEXT("[SelectDiag] click pick: %s (nearest %s at %.0f px)"),
			Hit != INDEX_NONE ? *Candidates[Hit].Unit->GetName() : TEXT("empty ground"), *BestName, BestD);
	}
	if (Hit != INDEX_NONE) Selection->ClickUnit(Candidates[Hit].Unit.Get(), bAdditive);
	else Selection->ClickEmpty(bAdditive);
}

void AShamanPlayerController::GatherScreenCandidates(TArray<FShamanScreenCandidate>& Out) const
{
	Out.Reset();
	const UTribeSubsystem* Tribes = GetWorld() ? GetWorld()->GetSubsystem<UTribeSubsystem>() : nullptr;
	if (!Tribes) return;
	const int32 Tribe = GetPlayerTribe();
	TArray<AShamanUnitBase*> Units = Tribes->GetFollowers(Tribe); // this tribe's roster only
	if (AShamanUnitBase* S = Tribes->GetShaman(Tribe)) Units.AddUnique(S);
	for (AShamanUnitBase* U : Units)
	{
		if (!FShamanSelectionRules::IsSelectable(U, Tribe)) continue;
		const FVector L = U->GetActorLocation();
		if (!IsOnVisibleSide(L)) continue; // over the planet's horizon: not visible, not pickable
		const FVector Up = FShamanSpace::GetUp(this, L);
		const float Half = U->GetCapsuleComponent() ? U->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() : 90.f;
		FShamanScreenCandidate C;
		C.Unit = U;
		C.bOnScreen = ProjectWorldLocationToScreen(L - Up * Half, C.Feet, false) && ProjectWorldLocationToScreen(L + Up * Half, C.Head, false);
		Out.Add(C);
	}
}

// ---- Handlers ------------------------------------------------------------------------------------------------------------

void AShamanPlayerController::OnToggleModePressed() { ToggleControlMode(); }

void AShamanPlayerController::OnSelectPressed()
{
	float X = 0.f, Y = 0.f;
	const bool bMouse = GetMousePosition(X, Y);
	if (SelectionDiagnostics()) { UE_LOG(LogShaman, Log, TEXT("[SelectDiag] LMB pressed: mouse %s (%.0f,%.0f)"), bMouse ? TEXT("ok") : TEXT("UNAVAILABLE"), X, Y); }
	if (!bMouse) return;
	if (HandlePanelClick(FVector2D(X, Y))) return; // the panel takes the click: no selection gesture
	if (IsPlacing())
	{
		// 3.2: LMB places the building (Shift keeps placing for another one).
		FVector Ground;
		if (!GetGroundUnderScreen(FVector2D(X, Y), Ground)) { UE_LOG(LogShaman, Log, TEXT("[Build] no ground under the cursor")); return; }
		const bool bShift = IsInputKeyDown(EKeys::LeftShift) || IsInputKeyDown(EKeys::RightShift);
		if (CommandPlaceBuilding(Ground, Selection ? Selection->GetSelectedUnits() : TArray<AShamanUnitBase*>()) && !bShift) CancelPlacement();
		return;
	}
	if (IsCastingSpell())
	{
		FVector Where;
		if (FindCastPoint(ArmedSpell, FVector2D(X, Y), Where)) PressSpell(Where, IsInputKeyDown(EKeys::LeftShift) || IsInputKeyDown(EKeys::RightShift));
		return;
	}
	BeginSelectGesture(FVector2D(X, Y));
}

// ---- Casting in RTS mode -------------------------------------------------------------------------------------------------

bool AShamanPlayerController::ArmSpell(FName SpellId)
{
	AShamanCharacter* S = Cast<AShamanCharacter>(GetPawn());
	DisarmSpell();
	if (!S || !S->IsAlive() || !S->SelectSpell(SpellId)) return false;
	CancelPlacement();
	CancelSelectGesture();
	ArmedSpell = SpellId;
	return true;
}

void AShamanPlayerController::DisarmSpell()
{
	ArmedSpell = NAME_None;
	bCastCursor = false;
	if (AShamanCharacter* S = Cast<AShamanCharacter>(GetPawn())) S->CancelLine();
}

bool AShamanPlayerController::PressSpell(const FVector& Where, bool bKeepArmed)
{
	AShamanCharacter* S = Cast<AShamanCharacter>(GetPawn());
	if (!S || !IsCastingSpell()) return false;
	S->SelectSpell(ArmedSpell);
	if (S->GetLineLength(ArmedSpell) > 0.f) { S->PressLine(ArmedSpell, Where); return false; }
	if (!S->PressCast(ArmedSpell, Where)) return false; // refused, or a super spell that asks first: still armed
	if (!bKeepArmed) DisarmSpell();
	return true;
}

bool AShamanPlayerController::ReleaseSpell(const FVector& Where, bool bKeepArmed)
{
	AShamanCharacter* S = Cast<AShamanCharacter>(GetPawn());
	if (!S || !S->IsAimingLine()) return false;
	const bool bCast = S->ReleaseLine(Where);
	if (bCast && !bKeepArmed) DisarmSpell();
	return bCast;
}

bool AShamanPlayerController::FindCastPoint(FName SpellId, const FVector2D& ScreenPos, FVector& Out) const
{
	const AShamanCharacter* S = Cast<AShamanCharacter>(GetPawn());
	const FSpellRow* Spell = S ? S->Spells->GetSpellRow(SpellId) : nullptr;
	if (!Spell) return false;
	const USpellEffect* Effect = S->EffectDispatcher->FindEffect(Spell->EffectId);
	if (Spell->Targeting == ESpellTargeting::Projectile || (Effect && Effect->AimsAtUnits()))
	{
		TArray<FShamanScreenCandidate> Near;
		for (TActorIterator<AShamanUnitBase> It(GetWorld()); It; ++It)
		{
			AShamanUnitBase* U = *It;
			// Invisible enemies stay unnoticed; the far side of the planet can't be picked.
			if (!IsValid(U) || U == S || U->IsHidden() || !IsOnVisibleSide(U->GetActorLocation()) || !FShamanTargetRules::CanTarget(S, U, Spell->TargetFilter, Spell->bFriendlyFire)) continue;
			const FVector Half = FShamanSpace::GetUp(this, U->GetActorLocation()) * U->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
			FShamanScreenCandidate C;
			C.Unit = U;
			C.bOnScreen = ProjectWorldLocationToScreen(U->GetActorLocation() - Half, C.Feet, false) && ProjectWorldLocationToScreen(U->GetActorLocation() + Half, C.Head, false);
			Near.Add(C);
		}
		const int32 Hit = FShamanSelectionRules::PickClosest(Near, ScreenPos, SelectionSettings.PickRadiusPx);
		if (Hit != INDEX_NONE) { Out = Near[Hit].Unit->GetActorLocation(); return true; }
	}
	return GetGroundUnderScreen(ScreenPos, Out);
}

void AShamanPlayerController::SelectShaman()
{
	RefreshPlayerTribe();
	AShamanUnitBase* S = Cast<AShamanUnitBase>(GetPawn());
	if (!S || !Selection || !S->IsAlive()) return;
	Selection->SelectUnits({ S }, false);
	const double Now = GetWorld()->GetRealTimeSeconds();
	if (Now - LastSelectShamanTime < 0.4) FocusCameraOnShaman();
	LastSelectShamanTime = Now;
}

int32 AShamanPlayerController::CommandManTower(const TArray<AShamanUnitBase*>& Units, ABuildingActor* InTower)
{
	RefreshPlayerTribe();
	const int32 Tribe = GetPlayerTribe();
	if (!IsValid(InTower) || !InTower->IsGuardTower() || InTower->GetTribeId() != Tribe) return 0;
	const FVector Foot = InTower->GetActorLocation();
	// She goes first, then those nearest, as many as fit.
	TArray<AShamanUnitBase*> Climbers;
	for (AShamanUnitBase* U : Units)
		if (FShamanSelectionRules::IsSelectable(U, Tribe) && !U->IsIllusion() && (!U->IsShaman() || U == GetPawn())) Climbers.AddUnique(U);
	if (Climbers.Num() == 0) return 0;
	Climbers.Sort([&](const AShamanUnitBase& A, const AShamanUnitBase& B)
	{
		if (A.IsShaman() != B.IsShaman()) return A.IsShaman();
		return FShamanSpace::HorizontalDistance(this, A.GetActorLocation(), Foot) < FShamanSpace::HorizontalDistance(this, B.GetActorLocation(), Foot);
	});
	const AShamanUnitBase* Up = InTower->GetTowerOccupant();
	const int32 Places = InTower->GetTowerCapacity() - (Up && Up->IsShaman() && !Climbers.Contains(Up) ? 1 : 0);
	if (Places <= 0)
	{
		UE_LOG(LogShaman, Log, TEXT("[Command] the Shaman is up there: the selection guards the tower"));
		return CommandGuardTarget(Units, InTower);
	}
	Climbers.SetNum(FMath::Min(Climbers.Num(), Places));
	int32 Ordered = 0;
	for (AShamanUnitBase* Climber : Climbers)
	{
		if (!Climber->IsShaman())
		{
			if (TakeBravesForOrder({ Climber }).Num() > 0) { Climber->SetTowerOrder(InTower); ++Ordered; } // its task is dropped
			continue;
		}
		++Ordered;
		if (Climber->IsAtTower(InTower) && !Climber->GetTower() && Climber->EnterTower(InTower)) StopShamanMove(TEXT("at the tower"));
		else if (Climber->GetTower() != InTower)
		{
			StartShamanMove(Foot + FShamanSpace::HorizontalDirection(this, Foot, Climber->GetActorLocation()) * (InTower->GetFootprintRadius() + 80.f));
			ShamanTowerGoal = InTower;
		}
	}
	TArray<AShamanUnitBase*> Rest = Units;
	Rest.RemoveAll([&Climbers](const AShamanUnitBase* U) { return Climbers.Contains(U); });
	if (InTower->NeedsRepair())
	{
		const TArray<AShamanUnitBase*> Braves = Rest.FilterByPredicate([](const AShamanUnitBase* U) { return IsValid(U) && U->GetRow().Role == EUnitRole::Brave; });
		if (Braves.Num() > 0) Ordered += CommandBuild(Braves, InTower);
		Rest.RemoveAll([](const AShamanUnitBase* U) { return !IsValid(U) || U->GetRow().Role == EUnitRole::Brave; });
	}
	Rest.RemoveAll([](const AShamanUnitBase* U) { return !IsValid(U) || U->IsShaman(); });
	if (Rest.Num() > 0) Ordered += CommandGuardTarget(Rest, InTower);
	MarkCommand(Foot, true);
	UE_LOG(LogShaman, Log, TEXT("[Command] %d climb %s (%d unit(s) ordered)"), Climbers.Num(), *InTower->GetName(), Ordered);
	return Ordered;
}

int32 AShamanPlayerController::SelectRole(EUnitRole Kind, bool bAdditive)
{
	RefreshPlayerTribe();
	const UTribeSubsystem* Tribes = GetWorld() ? GetWorld()->GetSubsystem<UTribeSubsystem>() : nullptr;
	if (!Tribes || !Selection) return 0;
	TArray<AShamanUnitBase*> Units;
	for (AShamanUnitBase* U : Tribes->GetFollowers(GetPlayerTribe()))
		if (U->GetRow().Role == Kind && FShamanSelectionRules::IsSelectable(U, GetPlayerTribe())) Units.Add(U);
	Selection->SelectUnits(Units, bAdditive);
	return Units.Num();
}

bool AShamanPlayerController::HandlePanelClick(const FVector2D& ScreenPos)
{
	AShamanHUD* HUD = Cast<AShamanHUD>(GetHUD());
	const FShamanPanelHit Hit = HUD ? HUD->HitTestPanel(ScreenPos) : FShamanPanelHit();
	switch (Hit.Part)
	{
	case EShamanPanelPart::None: return false;
	case EShamanPanelPart::Tab: HUD->OpenTab((EShamanPanelTab)Hit.Index, true); return true;
	case EShamanPanelPart::Help: HUD->ToggleHelp(); return true;
	case EShamanPanelPart::Map:
	{
		FVector Place;
		if (RTSCamera && HUD->GetMapPlace(ScreenPos, Place)) RTSCamera->FocusOn(Place);
		return true;
	}
	case EShamanPanelPart::Shaman: SelectShaman(); return true;
	case EShamanPanelPart::Units:
		SelectRole(FShamanSidePanelLayout::Roles[Hit.Index], IsInputKeyDown(EKeys::LeftShift) || IsInputKeyDown(EKeys::RightShift));
		return true;
	case EShamanPanelPart::Tile: break;
	default: return true; // the panel itself: takes the click, does nothing
	}
	if (HUD->GetPanelTab() == EShamanPanelTab::Buildings)
	{
		if (HUD->GetPanelBuildings().IsValidIndex(Hit.Index)) BeginPlacement(HUD->GetPanelBuildings()[Hit.Index]);
		return true;
	}
	if (!HUD->GetSpellPanelModel().Slots.IsValidIndex(Hit.Index)) return true;
	const FShamanSpellSlot Slot = HUD->GetSpellPanelModel().Slots[Hit.Index];
	AShamanCharacter* S = Cast<AShamanCharacter>(GetPawn());
	if (Slot.State == EShamanSpellSlotState::Available && S && ArmSpell(Slot.SpellId))
	{
		UE_LOG(LogShaman, Log, TEXT("[SpellPanel] %s ready: LMB in the world casts it, RMB puts it away"),
			*Slot.SpellId.ToString());
	}
	else
	{
		// Undiscovered / locked tiles must not reveal which spell they are.
		const FString Why = Slot.State == EShamanSpellSlotState::Discoverable ? FString(TEXT("undiscovered spell (learn it on this map first)"))
			: Slot.State == EShamanSpellSlotState::Locked ? FString(TEXT("locked spell (not available on this map)"))
			: FString::Printf(TEXT("%s has no effect yet"), *Slot.SpellId.ToString());
		UE_LOG(LogShaman, Log, TEXT("[SpellPanel] %s: not selectable"), *Why);
	}
	return true;
}

bool AShamanPlayerController::HandlePanelRightClick(const FVector2D& ScreenPos)
{
	const AShamanHUD* HUD = Cast<AShamanHUD>(GetHUD());
	const FShamanPanelHit Hit = HUD ? HUD->HitTestPanel(ScreenPos) : FShamanPanelHit();
	if (Hit.Part == EShamanPanelPart::None) return false;
	if (Hit.Part != EShamanPanelPart::Tile || HUD->GetPanelTab() != EShamanPanelTab::Spells || !HUD->GetSpellPanelModel().Slots.IsValidIndex(Hit.Index))
	{
		if (IsPlacing()) CancelPlacement(); // as a right click anywhere else
		return true;
	}
	const FShamanSpellSlot Slot = HUD->GetSpellPanelModel().Slots[Hit.Index];
	AShamanCharacter* S = Cast<AShamanCharacter>(GetPawn());
	if (S && S->Spells && Slot.State == EShamanSpellSlotState::Available && S->Spells->ToggleSpellCharging(Slot.SpellId))
	{
		UE_LOG(LogShaman, Log, TEXT("[SpellPanel] %s charging %s (%d spell(s) now share the mana)"), *Slot.SpellId.ToString(),
			S->Spells->IsCharging(Slot.SpellId) ? TEXT("ON") : TEXT("OFF"), S->Spells->GetActiveChargingCount());
	}
	else
	{
		UE_LOG(LogShaman, Log, TEXT("[SpellPanel] right-click: this tile cannot charge (%s)"),
			Slot.State == EShamanSpellSlotState::Discoverable ? TEXT("undiscovered")
			: Slot.State == EShamanSpellSlotState::Locked ? TEXT("locked")
			: Slot.State == EShamanSpellSlotState::Unimplemented ? TEXT("no effect yet")
			: Slot.IsTemporaryOnly() ? TEXT("temporary charges never recharge")
			: !Slot.bChargeEconomy ? TEXT("spell charges are off: reimport Spells.csv") : TEXT("no charge data"));
	}
	return true;
}

void AShamanPlayerController::ShamanSelectionDump()
{
	RefreshPlayerTribe();
	TArray<FShamanScreenCandidate> Candidates;
	GatherScreenCandidates(Candidates);
	const UTribeSubsystem* Tribes = GetWorld() ? GetWorld()->GetSubsystem<UTribeSubsystem>() : nullptr;
	const int32 Tribe = GetPlayerTribe();
	UE_LOG(LogShaman, Log, TEXT("[SelectDiag] mode %s, pawn %s (tribe %d), selection tribe %d, roster %d follower(s), %d candidate(s), %d selected"),
		Mode == EShamanControlMode::RTS ? TEXT("RTS") : TEXT("SHAMAN"), GetPawn() ? *GetPawn()->GetName() : TEXT("none"), Tribe,
		Selection ? Selection->GetPlayerTribe() : -99, Tribes ? Tribes->GetFollowers(Tribe).Num() : -1, Candidates.Num(), Selection ? Selection->Num() : 0);
	for (const FShamanScreenCandidate& C : Candidates)
	{
		const AShamanUnitBase* U = C.Unit.Get();
		if (!U) continue;
		const UTribeMemberComponent* M = U->TribeMember;
		UE_LOG(LogShaman, Log, TEXT("[SelectDiag]   %s on screen %d feet (%.0f,%.0f) head (%.0f,%.0f) order %s task #%d state %s dist to Shaman %.0f"),
			*U->GetName(), C.bOnScreen ? 1 : 0, C.Feet.X, C.Feet.Y, C.Head.X, C.Head.Y, OrderName(U->GetOrder()),
			M ? M->GetCurrentTaskId() : -1, M ? FTribeTaskRules::SimStateName(M->GetSimState()) : TEXT("-"),
			GetPawn() ? FShamanSpace::HorizontalDistance(this, U->GetActorLocation(), GetPawn()->GetActorLocation()) : -1.f);
	}
}

void AShamanPlayerController::OnSelectReleased()
{
	float X = 0.f, Y = 0.f;
	const AShamanCharacter* S = Cast<AShamanCharacter>(GetPawn());
	if (S && S->IsAimingLine())
	{
		// Let go over the sky or outside the window: the last spot on the ground counts.
		FVector Where = CastCursor;
		if (GetMousePosition(X, Y)) FindCastPoint(ArmedSpell, FVector2D(X, Y), Where);
		ReleaseSpell(Where, IsInputKeyDown(EKeys::LeftShift) || IsInputKeyDown(EKeys::RightShift));
		return;
	}
	const FVector2D Pos = GetMousePosition(X, Y) ? FVector2D(X, Y) : DragCurrent; // released outside the viewport: last known
	EndSelectGesture(Pos, IsInputKeyDown(EKeys::LeftShift) || IsInputKeyDown(EKeys::RightShift));
}

void AShamanPlayerController::OnOrbitPressed()
{
	float X = 0.f, Y = 0.f;
	if (GetMousePosition(X, Y)) LastMouse = FVector2D(X, Y);
	bOrbiting = true;
}

void AShamanPlayerController::OnOrbitReleased() { bOrbiting = false; }
void AShamanPlayerController::OnZoomIn() { ZoomMapOrCamera(1); }
void AShamanPlayerController::OnZoomOut() { ZoomMapOrCamera(-1); }

void AShamanPlayerController::ZoomMapOrCamera(int32 Steps)
{
	float X = 0.f, Y = 0.f;
	AShamanHUD* HUD = Cast<AShamanHUD>(GetHUD());
	if (HUD && GetMousePosition(X, Y) && HUD->HitTestPanel(FVector2D(X, Y)).Part == EShamanPanelPart::Map) HUD->ZoomMap(Steps);
	else ZoomCamera((float)Steps);
}
void AShamanPlayerController::OnFocusSelection() { FocusCameraOnSelection(); }
void AShamanPlayerController::OnFocusShaman() { FocusCameraOnShaman(); }
void AShamanPlayerController::OnClearSelection()
{
	if (IsCastingSpell()) { DisarmSpell(); return; }
	if (IsPlacing()) { CancelPlacement(); return; } // Backspace / Esc first leaves placement, then clears the selection
	CancelSelectGesture();
	if (Selection) Selection->ClearSelection();
}
void AShamanPlayerController::OnToggleDebug() { ShamanDebug::Toggle(); }

// ---- RTS commands ------------------------------------------------------------------------------------------------------

void AShamanPlayerController::OnCommandPressed()
{
	float X = 0.f, Y = 0.f;
	if (!GetMousePosition(X, Y) || !Selection) return;
	const FVector2D Mouse(X, Y);
	if (HandlePanelRightClick(Mouse)) return; // the panel takes the click (charging on/off): no world command
	if (IsCastingSpell()) { DisarmSpell(); return; } // RMB puts the spell away
	if (IsPlacing()) { CancelPlacement(); return; } // RMB leaves placement
	CancelSelectGesture();
	RefreshPlayerTribe();
	const TArray<AShamanUnitBase*> Units = Selection->GetSelectedUnits();
	if (Units.Num() == 0)
	{
		UE_LOG(LogShaman, Log, TEXT("[Command] nothing selected: select units with LMB first"));
		return;
	}
	const bool bCtrl = IsInputKeyDown(EKeys::LeftControl) || IsInputKeyDown(EKeys::RightControl);
	const bool bAlt = IsInputKeyDown(EKeys::LeftAlt) || IsInputKeyDown(EKeys::RightAlt);
	AShamanGuardFlag* Flag = PickGuardFlag(Mouse);

	if (bCtrl && !bAlt)
	{
		// Ctrl+RMB: flags one after another make a patrol loop.
		if (Flag) AddRoutePoint(Units, Flag->GetActorLocation());
		else UE_LOG(LogShaman, Log, TEXT("[Command] Ctrl+right-click a guard flag to add it to a patrol (Ctrl+Alt+right-click for ground points)"));
		return;
	}
	if (bCtrl && bAlt)
	{
		// Ctrl+Alt+RMB: ground points make a patrol loop; a double-click guards that spot.
		FVector Point;
		if (Flag) Point = Flag->GetActorLocation();
		else if (!GetGroundUnderScreen(Mouse, Point)) { UE_LOG(LogShaman, Log, TEXT("[Command] no ground under the cursor")); return; }
		HandleGroundRouteClick(Units, Point, Mouse, GetWorld()->GetRealTimeSeconds());
		return;
	}
	CloseRoute();

	// A boat, before its crew: an enemy's is attacked, any other is boarded.
	if (AShamanVehicle* Boat = PickVehicle(Mouse))
	{
		const bool bEnemy = Boat->GetAboard().Num() > 0 && FShamanTargetRules::AreHostile(GetPlayerTribe(), Boat->GetTribeId());
		if (!bEnemy) { CommandBoard(Units, Boat); return; }
		if (CommandAttackVehicle(Units, Boat, IsInputKeyDown(EKeys::LeftShift) || IsInputKeyDown(EKeys::RightShift)) > 0) return;
	}
	// Whatever else is meant on land: those aboard sail there first.
	FVector Under;
	if (GetGroundUnderScreen(Mouse, Under))
	{
		if ((IsInputKeyDown(EKeys::LeftShift) || IsInputKeyDown(EKeys::RightShift)) && CommandHover(Units, Under) > 0) return;
		SailWith(Units, Under);
	}

	// Right-click on the player's Shaman: the selected Braves guard her.
	TArray<FShamanScreenCandidate> Candidates;
	GatherScreenCandidates(Candidates);
	const int32 Hit = FShamanSelectionRules::PickClosest(Candidates, Mouse, SelectionSettings.PickRadiusPx);
	if (Hit != INDEX_NONE && Candidates[Hit].Unit.IsValid() && Candidates[Hit].Unit->IsShaman())
	{
		CommandGuardShaman(Units);
		return;
	}
	if (Flag) { CommandGuardTarget(Units, Flag); return; }
	if (AActor* Building = PickOwnBuilding(Mouse))
	{
		// 3.2: a site or a damaged building gets builders. 3.3: a training building takes the selected Braves in.
		// Population: Braves move into a house with room. Otherwise the selection guards it, as before.
		ABuildingActor* B = Cast<ABuildingActor>(Building);
		if (B && B->IsUpgradeOrdered())
		{
			// An upgrade under way: the Braves help with it, the others do what they do at any such building.
			TArray<AShamanUnitBase*> Braves, Others;
			for (AShamanUnitBase* U : Units) (U->GetRow().Role == EUnitRole::Brave ? Braves : Others).Add(U);
			if (Braves.Num() > 0) CommandBuild(Braves, B);
			if (Others.Num() > 0 && (!B->IsGuardTower() || CommandManTower(Others, B) == 0)) CommandGuardTarget(Others, B);
		}
		else if (B && B->IsGuardTower() && CommandManTower(Units, B) > 0) {}
		else if (B && (B->IsUnderConstruction() || B->NeedsRepair())) CommandBuild(Units, B);
		else if (B && B->IsTrainingBuilding() && CommandTrain(Units, B) > 0) {}
		else if (B && B->IsHouse() && CommandLiveIn(Units, B) > 0) {}
		else CommandGuardTarget(Units, Building);
		return;
	}
	// An enemy building: destroy it. One that can't be harmed: walk there, as before.
	if (ABuildingActor* Enemy = PickBuilding(Mouse))
		if (CommandAttack(Units, Enemy) > 0) return;
	// Sacred ground: Braves pray for a circle there. Without Braves in the selection: walk there.
	if (AShamanSacredGround* Sacred = PickSacredGround(Mouse))
		if (CommandPray(Units, Sacred) > 0) return;
	if (AMonumentActor* Monument = PickMonument(Mouse))
	{
		const bool bWorships = CommandWorship(Units, Monument);
		if (CommandGatherIncense(Units, Monument) > 0) return;
		if (bWorships)
		{
			TArray<AShamanUnitBase*> Rest = Units; // the others come along
			Rest.Remove(Cast<AShamanUnitBase>(GetPawn()));
			if (Rest.Num() > 0) CommandMove(Rest, ShamanMoveGoal);
			return;
		}
	}
	if (AResourceNode* Node = PickResourceNode(Mouse)) { CommandGather(Units, Node); return; }
	FVector Ground;
	if (!GetGroundUnderScreen(Mouse, Ground))
	{
		UE_LOG(LogShaman, Log, TEXT("[Command] no ground under the cursor"));
		return;
	}
	CommandMove(Units, Ground);
}

bool AShamanPlayerController::GetGroundUnderScreen(const FVector2D& ScreenPos, FVector& OutGround) const
{
	FVector Origin, Dir;
	if (!DeprojectScreenPositionToWorld(ScreenPos.X, ScreenPos.Y, Origin, Dir) || Dir.IsNearlyZero()) return false;
	FHitResult Hit;
	FCollisionQueryParams Params(TEXT("ShamanRTSCommand"), true, GetPawn());
	const FVector End = Origin + Dir * 500000.f;
	FVector Point;
	bool bFound = GetWorld()->LineTraceSingleByObjectType(Hit, Origin, End, FCollisionObjectQueryParams(ECC_WorldStatic), Params);
	if (bFound) Point = Hit.ImpactPoint;
	FPlanetFrame Planet;
	if (!bFound && FShamanSpace::GetPlanet(this, Planet))
	{
		// No collision hit (terrain collision still cooking, or none): intersect the ray with the base sphere.
		const FVector L = Origin - Planet.Center;
		const float B = FVector::DotProduct(L, Dir), C = L.SizeSquared() - FMath::Square(Planet.Radius);
		const float Disc = B * B - C;
		if (Disc >= 0.f)
		{
			const float T = -B - FMath::Sqrt(Disc);
			if (T > 0.f) { Point = Origin + Dir * T; bFound = true; }
		}
	}
	// What the player sees and means is the water: without this, a click on the sea went on to the seabed far behind, or to
	// the next shore.
	const double Sea = FShamanSpace::RayToSea(this, Origin, Dir);
	if (Sea > 0.0 && (!bFound || Sea < FVector::DotProduct(Point - Origin, Dir))) { Point = Origin + Dir * Sea; bFound = true; }
	if (!bFound) return false;
	// Clicked a rooftop or a tree: the order goes to the ground under it.
	if (!FShamanSpace::ProjectToGround(this, Point, OutGround)) OutGround = Point;
	return true;
}

int32 AShamanPlayerController::CommandMove(const TArray<AShamanUnitBase*>& Units, const FVector& Ground)
{
	RefreshPlayerTribe();
	const int32 Tribe = GetPlayerTribe();
	UTribeSubsystem* Tribes = GetWorld() ? GetWorld()->GetSubsystem<UTribeSubsystem>() : nullptr;
	UTribeComponent* TC = Tribes ? Tribes->GetTribeComponent(Tribe) : nullptr;

	const int32 Boats = SailWith(Units, Ground);
	const UShamanTerrainSubsystem* Planet = UShamanTerrainSubsystem::Get(this);
	const bool bSea = Planet && Planet->IsPlanetActive() && Planet->IsDrowningDepth(Ground);
	int32 Sailing = 0;

	TArray<AShamanUnitBase*> Braves;
	bool bShaman = false;
	for (AShamanUnitBase* U : Units)
	{
		if (!FShamanSelectionRules::IsSelectable(U, Tribe)) continue;
		if (bSea && U->GetVehicle()) // stays aboard
		{
			++Sailing;
			if (U->IsShaman()) StopShamanMove(TEXT("sails"));
			else if (TakeBravesForOrder({ U }).Num() > 0) U->SetVehicleOrder(U->GetVehicle());
			continue;
		}
		if (U->IsShaman()) { bShaman |= (U == GetPawn()); continue; }
		Braves.AddUnique(U);
	}
	// Closest Braves take the inner slots (shorter, less crossing paths).
	Braves.Sort([&Ground](const AShamanUnitBase& A, const AShamanUnitBase& B)
	{
		return FVector::DistSquared(A.GetActorLocation(), Ground) < FVector::DistSquared(B.GetActorLocation(), Ground);
	});
	TArray<FVector2D> Offsets;
	FShamanCommandRules::FormationOffsets(Braves.Num() + (bShaman ? 1 : 0), SelectionSettings.FormationSpacing, Offsets);

	int32 Slot = 0, Ordered = Sailing, Refused = 0;
	if (bShaman) { StartShamanMove(Ground); ++Slot; ++Ordered; } // the Shaman takes the centre

	const FGameplayTag MoveTag = FGameplayTag::RequestGameplayTag(TEXT("Task.MoveTo"), /*ErrorIfNotFound*/ false);
	for (AShamanUnitBase* B : Braves)
	{
		FVector Dest = FShamanSpace::OffsetAlongGround(this, Ground, Offsets[Slot++]);
		FVector OnGround;
		if (FShamanSpace::ProjectToGround(this, Dest, OnGround)) Dest = OnGround;
		UTribeMemberComponent* M = B->TribeMember;
		bool bTask = false;
		if (TC && M && MoveTag.IsValid())
		{
			// A player command replaces whatever the unit was doing (its old task ends as Cancelled / PlayerCommand).
			if (M->HasTask()) TC->CancelTask(M->GetCurrentTaskId(), TEXT("PlayerCommand"));
			const int32 Id = TC->CreateTask(MoveTag, ETribeTaskPriority::High, nullptr, Dest, true, TEXT("PlayerCommand"));
			bTask = Id != INDEX_NONE && TC->AssignTask(Id, M) && TC->StartTask(Id);
			FTribeTask T;
			if (!bTask && Id != INDEX_NONE && TC->GetTask(Id, T) && T.IsOpen()) TC->CancelTask(Id, TEXT("PlayerCommandRefused"));
		}
		if (!bTask)
		{
			++Refused;
			UE_LOG(LogShaman, Log, TEXT("[Command] %s could not take a move task (unavailable); it will still walk there and hold"), *B->GetName());
		}
		// After arriving (or if the task could not run / the spot is unreachable) the Brave holds this spot instead of
		// returning to its default order. It defends itself there (Phase 1 leash around the hold point).
		B->SetOrder(EFollowerOrder::HoldPosition, Dest);
		++Ordered;
	}

	LastCommandLocation = Ground;
	LastCommandTime = GetWorld()->GetTimeSeconds();
	bLastCommandGuard = false;
	UE_LOG(LogShaman, Log, TEXT("[Command] move: %d boat(s), %d Brave(s)%s to (%.0f, %.0f, %.0f)%s"), Boats, Braves.Num(), bShaman ? TEXT(" + Shaman") : TEXT(""),
		Ground.X, Ground.Y, Ground.Z, Refused > 0 ? *FString::Printf(TEXT(", %d without a task"), Refused) : TEXT(""));
	return Ordered;
}

int32 AShamanPlayerController::CommandGuardShaman(const TArray<AShamanUnitBase*>& Units)
{
	RefreshPlayerTribe();
	const int32 Tribe = GetPlayerTribe();
	UTribeSubsystem* Tribes = GetWorld() ? GetWorld()->GetSubsystem<UTribeSubsystem>() : nullptr;
	AShamanUnitBase* S = Tribes ? Tribes->GetShaman(Tribe) : nullptr;
	if (!S || !S->IsAlive())
	{
		UE_LOG(LogShaman, Log, TEXT("[Command] guard: the Shaman is not alive"));
		return 0;
	}
	if (!S->GetVehicle()) SailWith(Units, S->GetActorLocation());
	const int32 N = IssueGuard(TakeBravesForOrder(Units), EFollowerOrder::GuardShaman, nullptr, S->GetActorLocation(), SelectionSettings.GuardShamanRadius);
	UE_LOG(LogShaman, Log, TEXT("[Command] guard Shaman: %d Brave(s) circling her"), N);
	return N;
}

bool AShamanPlayerController::GetLastCommand(FVector& OutLocation, float& OutAge, bool& bOutGuard) const
{
	if (LastCommandTime < 0.0 || !GetWorld()) return false;
	OutLocation = LastCommandLocation;
	OutAge = (float)(GetWorld()->GetTimeSeconds() - LastCommandTime);
	bOutGuard = bLastCommandGuard;
	return true;
}

void AShamanPlayerController::StartShamanMove(const FVector& Goal)
{
	const APawn* P = GetPawn();
	if (!P) return;
	if (AShamanCharacter* S = Cast<AShamanCharacter>(GetPawn())) { S->LeaveTower(); S->StopWorship(); }
	ShamanWorshipGoal = nullptr;
	ShamanTowerGoal = nullptr;
	ShamanBoatGoal = nullptr;
	bShamanGoesAshore = false;
	ShamanPath.Reset();
	ShamanPathIndex = 0;
	if (const AShamanUnitBase* Aboard = Cast<AShamanUnitBase>(P); Aboard && Aboard->GetVehicle())
	{
		ShamanMoveGoal = Goal; // UpdateShamanMove, once the boat lies at a shore
		bShamanGoesAshore = true;
		return;
	}
	const FVector Start = P->GetActorLocation();
	const UShamanTerrainSubsystem* Terrain = UShamanTerrainSubsystem::Get(this);
	if (Terrain && Terrain->IsPlanetActive())
	{
		const FShamanSurfacePath Path = FShamanSurfaceNavigation::Get().FindPath(*Terrain, Start, Goal);
		if (Path.bValid) ShamanPath = Path.Points;
		ShamanMoveGoal = Goal;
		ShamanPathRevision = Terrain->GetGroundRevision();
		ShamanPathTime = GetWorld()->GetTimeSeconds();
	}
	else if (const UNavigationPath* NavPath = UNavigationSystemV1::FindPathToLocationSynchronously(this, Start, Goal, const_cast<APawn*>(P)))
	{
		if (NavPath->IsValid())
			for (int32 i = 1; i < NavPath->PathPoints.Num(); ++i) ShamanPath.Add(NavPath->PathPoints[i]);
	}
	const bool bStraight = ShamanPath.Num() == 0;
	if (bStraight) ShamanPath.Add(Goal); // no navigation data: walk straight; the stuck check ends it if blocked
	ShamanBestDistance = FShamanSpace::HorizontalDistance(this, Start, ShamanPath[0]);
	ShamanLastProgressTime = GetWorld()->GetTimeSeconds();
	UE_LOG(LogShaman, Log, TEXT("[Command] Shaman walking to (%.0f, %.0f, %.0f): %d waypoint(s)%s"), Goal.X, Goal.Y, Goal.Z, ShamanPath.Num(),
		bStraight ? TEXT(" (no path found: straight line)") : TEXT(""));
}

void AShamanPlayerController::StopShamanMove(const TCHAR* Why)
{
	ShamanWorshipGoal = nullptr;
	ShamanTowerGoal = nullptr;
	ShamanBoatGoal = nullptr;
	bShamanGoesAshore = false;
	if (ShamanPath.Num() == 0) return;
	ShamanPath.Reset();
	ShamanPathIndex = 0;
	UE_LOG(LogShaman, Log, TEXT("[Command] Shaman move ended: %s"), Why);
}

void AShamanPlayerController::UpdateShamanMove()
{
	AShamanUnitBase* S = Cast<AShamanUnitBase>(GetPawn());
	if (bShamanGoesAshore)
	{
		AShamanVehicle* Boat = S && S->IsAlive() ? S->GetVehicle() : nullptr;
		if (!Boat) { bShamanGoesAshore = false; return; }
		if (Boat->IsBusy()) return;
		bShamanGoesAshore = false;
		const FVector Goal = ShamanMoveGoal;
		const TWeakObjectPtr<AMonumentActor> Worship = ShamanWorshipGoal;
		const auto Next = ShamanBoatGoal;
		if (Boat->Disembark(S, &Goal)) { StartShamanMove(Goal); ShamanWorshipGoal = Worship; ShamanBoatGoal = Next; }
		return;
	}
	if (ShamanPath.Num() == 0) return;
	if (!S || !S->IsAlive()) { StopShamanMove(TEXT("Shaman down")); return; }
	if (AShamanVehicle* Boat = Cast<AShamanVehicle>(ShamanBoatGoal.Get()))
		if (Boat->IsInBoardingReach(S) && !Boat->IsBusy())
		{
			StopShamanMove(TEXT("at the boat"));
			S->EnterVehicle(Boat);
			return;
		}
	const double Now = GetWorld()->GetTimeSeconds();
	if (S->IsRagdolling()) { ShamanLastProgressTime = Now; return; } // knocked down: wait, do not count as stuck
	const FVector Here = S->GetActorLocation();
	if (ABuildingActor* Goal = ShamanTowerGoal.Get())
		if (S->IsAtTower(Goal))
		{
			StopShamanMove(TEXT("at the tower"));
			if (!S->EnterTower(Goal)) { UE_LOG(LogShaman, Log, TEXT("[Command] the tower can't be climbed now (on fire?)")); }
			return;
		}
	if (AMonumentActor* Monument = ShamanWorshipGoal.Get())
		if (FShamanSpace::HorizontalDistance(this, Here, Monument->GetActorLocation()) <= AShamanCharacter::WorshipReach - 50.f) // farther than she may stop short of her goal
		{
			StopShamanMove(TEXT("at the monument"));
			if (AShamanCharacter* Worshipper = Cast<AShamanCharacter>(S)) Worshipper->StartWorship(Monument);
			return;
		}
	const UShamanTerrainSubsystem* Terrain = UShamanTerrainSubsystem::Get(this);
	if (Terrain && Terrain->IsPlanetActive() && Terrain->GetGroundRevision() != ShamanPathRevision && Now - ShamanPathTime > 1.0)
	{
		// The ground changed under her way: a new one.
		const FShamanSurfacePath Path = FShamanSurfaceNavigation::Get().FindPath(*Terrain, Here, ShamanMoveGoal);
		ShamanPathRevision = Terrain->GetGroundRevision();
		ShamanPathTime = Now;
		if (Path.bValid && Path.Points.Num() > 0)
		{
			ShamanPath = Path.Points;
			ShamanPathIndex = 0;
			ShamanBestDistance = FShamanSpace::HorizontalDistance(this, Here, ShamanPath[0]);
		}
	}
	const bool bLast = ShamanPathIndex >= ShamanPath.Num() - 1;
	if (FShamanSpace::HorizontalDistance(this, Here, ShamanPath[ShamanPathIndex]) <= (bLast ? 90.f : 60.f))
	{
		if (bLast) { StopShamanMove(TEXT("arrived")); return; }
		++ShamanPathIndex;
		ShamanBestDistance = FShamanSpace::HorizontalDistance(this, Here, ShamanPath[ShamanPathIndex]);
		ShamanLastProgressTime = Now;
	}
	S->AddMovementInput(FShamanSpace::HorizontalDirection(this, Here, ShamanPath[ShamanPathIndex]), 1.f);
	const float ToGoal = FShamanSpace::HorizontalDistance(this, Here, ShamanPath[ShamanPathIndex]); // a detour leads away from the goal itself
	if (ToGoal < ShamanBestDistance - 50.f) { ShamanBestDistance = ToGoal; ShamanLastProgressTime = Now; }
	else if (Now - ShamanLastProgressTime > 4.0) StopShamanMove(TEXT("stuck (no progress for 4 s)"));
}

// ---- Guard / patrol orders and guard flags ------------------------------------------------------------------------------

TArray<AShamanUnitBase*> AShamanPlayerController::TakeBravesForOrder(const TArray<AShamanUnitBase*>& Units)
{
	RefreshPlayerTribe();
	const int32 Tribe = GetPlayerTribe();
	UTribeSubsystem* Tribes = GetWorld() ? GetWorld()->GetSubsystem<UTribeSubsystem>() : nullptr;
	UTribeComponent* TC = Tribes ? Tribes->GetTribeComponent(Tribe) : nullptr;
	TArray<AShamanUnitBase*> Out;
	for (AShamanUnitBase* U : Units)
	{
		if (!FShamanSelectionRules::IsSelectable(U, Tribe) || U->IsShaman()) continue; // the Shaman never guards / patrols
		if (TC && U->TribeMember && U->TribeMember->HasTask()) TC->CancelTask(U->TribeMember->GetCurrentTaskId(), TEXT("PlayerCommand"));
		Out.AddUnique(U);
	}
	return Out;
}

int32 AShamanPlayerController::IssueGuard(const TArray<AShamanUnitBase*>& Braves, EFollowerOrder Kind, AActor* Target, const FVector& Centre, float BaseRadius)
{
	if (Braves.Num() == 0) return 0;
	// Slots in the order the units already stand around the centre, so nobody crosses the ring to reach theirs.
	TArray<TPair<float, AShamanUnitBase*>> ByAngle;
	const FVector Probe = FShamanSpace::OffsetAlongGround(this, Centre, FVector2D(100.f, 0.f));
	const FVector XAxis = FShamanSpace::HorizontalDirection(this, Centre, Probe);
	const FVector YAxis = FVector::CrossProduct(FShamanSpace::GetUp(this, Centre), XAxis);
	for (AShamanUnitBase* B : Braves)
	{
		const FVector D = FShamanSpace::HorizontalDirection(this, Centre, B->GetActorLocation());
		float A = FMath::Atan2(FVector::DotProduct(D, YAxis), FVector::DotProduct(D, XAxis));
		if (A < 0.f) A += 2.f * PI;
		ByAngle.Add(TPair<float, AShamanUnitBase*>(A, B));
	}
	ByAngle.Sort([](const TPair<float, AShamanUnitBase*>& L, const TPair<float, AShamanUnitBase*>& R) { return L.Key < R.Key; });
	const float Radius = FShamanGuardRules::RingRadius(BaseRadius, Braves.Num(), SelectionSettings.GuardSpacing);
	for (int32 i = 0; i < ByAngle.Num(); ++i) ByAngle[i].Value->SetGuardOrder(Kind, Target, Centre, Radius, i, ByAngle.Num());
	MarkCommand(Centre, true);
	return ByAngle.Num();
}

void AShamanPlayerController::MarkCommand(const FVector& Where, bool bGuard)
{
	LastCommandLocation = Where;
	LastCommandTime = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	bLastCommandGuard = bGuard;
}

int32 AShamanPlayerController::CommandGuardTarget(const TArray<AShamanUnitBase*>& Units, AActor* Target)
{
	if (!Target) return 0;
	float Base = SelectionSettings.GuardSpotRadius;
	if (const AShamanGuardFlag* Flag = Cast<AShamanGuardFlag>(Target)) Base = Flag->GuardRadius;
	else
	{
		// A building: walk just outside its footprint.
		FVector Origin, Extent;
		Target->GetActorBounds(/*bOnlyColliding*/ true, Origin, Extent);
		Base = FVector2D(Extent.X, Extent.Y).Size() + SelectionSettings.GuardBuildingMargin;
	}
	const int32 N = IssueGuard(TakeBravesForOrder(Units), EFollowerOrder::GuardTarget, Target, Target->GetActorLocation(), Base);
	UE_LOG(LogShaman, Log, TEXT("[Command] guard %s: %d Brave(s)"), *Target->GetName(), N);
	return N;
}

int32 AShamanPlayerController::CommandGuardSpot(const TArray<AShamanUnitBase*>& Units, const FVector& Spot)
{
	const int32 N = IssueGuard(TakeBravesForOrder(Units), EFollowerOrder::GuardSpot, nullptr, Spot, SelectionSettings.GuardSpotRadius);
	UE_LOG(LogShaman, Log, TEXT("[Command] guard spot (%.0f, %.0f, %.0f): %d Brave(s)"), Spot.X, Spot.Y, Spot.Z, N);
	return N;
}

int32 AShamanPlayerController::CommandPatrol(const TArray<AShamanUnitBase*>& Units, const TArray<FVector>& Points)
{
	if (Points.Num() == 0) return 0;
	const TArray<AShamanUnitBase*> Braves = TakeBravesForOrder(Units);
	for (AShamanUnitBase* B : Braves)
		B->SetPatrolOrder(Points, FShamanGuardRules::NearestPoint(Points, B->GetActorLocation()));
	MarkCommand(Points.Last(), false);
	UE_LOG(LogShaman, Log, TEXT("[Command] patrol: %d Brave(s), %d point(s)"), Braves.Num(), Points.Num());
	return Braves.Num();
}

bool AShamanPlayerController::AddRoutePoint(const TArray<AShamanUnitBase*>& Units, const FVector& Point)
{
	if (!bRouteOpen) { RoutePoints.Reset(); bRouteOpen = true; }
	if (RoutePoints.Num() >= FMath::Max(1, MaxPatrolPoints))
	{
		UE_LOG(LogShaman, Log, TEXT("[Command] patrol route is full (%d points)"), RoutePoints.Num());
		return false;
	}
	RoutePoints.Add(Point);
	CommandPatrol(Units, RoutePoints);
	return true;
}

void AShamanPlayerController::CloseRoute()
{
	if (!bRouteOpen) return;
	bRouteOpen = false;
	LastGroundRouteClickTime = -1.0;
	UE_LOG(LogShaman, Log, TEXT("[Command] patrol route finished: %d point(s)"), RoutePoints.Num());
}

void AShamanPlayerController::HandleGroundRouteClick(const TArray<AShamanUnitBase*>& Units, const FVector& Point, const FVector2D& ScreenPos, double Now)
{
	if (FShamanGuardRules::IsDoubleClick(LastGroundRouteClickTime, LastGroundRouteClickPos, Now, ScreenPos))
	{
		// The first click of the pair already added a route point: a double-click means "guard this spot" instead.
		if (bRouteOpen && RoutePoints.Num() > 0) RoutePoints.Pop();
		bRouteOpen = false;
		RoutePoints.Reset();
		LastGroundRouteClickTime = -1.0;
		CommandGuardSpot(Units, Point);
		return;
	}
	LastGroundRouteClickTime = Now;
	LastGroundRouteClickPos = ScreenPos;
	AddRoutePoint(Units, Point);
}

AShamanGuardFlag* AShamanPlayerController::PlaceGuardFlag(const FVector& Ground)
{
	GuardFlags.RemoveAll([](const TWeakObjectPtr<AShamanGuardFlag>& F) { return !F.IsValid(); });
	if (GuardFlags.Num() >= FMath::Max(0, MaxGuardFlags))
	{
		UE_LOG(LogShaman, Log, TEXT("[Flag] limit reached (%d flags): remove one first (Delete over a flag)"), GuardFlags.Num());
		return nullptr;
	}
	RefreshPlayerTribe();
	AShamanGuardFlag* Flag = GetWorld()->SpawnActorDeferred<AShamanGuardFlag>(AShamanGuardFlag::StaticClass(), FTransform(Ground), this,
		nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!Flag) return nullptr;
	Flag->TribeId = GetPlayerTribe();
	Flag->FinishSpawning(FTransform(Ground));
	GuardFlags.Add(Flag);
	UE_LOG(LogShaman, Log, TEXT("[Flag] placed %s at (%.0f, %.0f, %.0f), tribe %d (%d/%d)"), *Flag->GetName(), Ground.X, Ground.Y, Ground.Z,
		Flag->TribeId, GuardFlags.Num(), MaxGuardFlags);
	return Flag;
}

bool AShamanPlayerController::RemoveGuardFlag(AShamanGuardFlag* Flag)
{
	if (!Flag || Flag->IsPendingKillPending() || Flag->GetTribeId() != GetPlayerTribe()) return false;
	GuardFlags.Remove(Flag);
	UE_LOG(LogShaman, Log, TEXT("[Flag] removed %s (its guards keep guarding the spot)"), *Flag->GetName());
	Flag->Destroy();
	return true;
}

TArray<AShamanGuardFlag*> AShamanPlayerController::GetGuardFlags() const
{
	TArray<AShamanGuardFlag*> Out;
	for (const TWeakObjectPtr<AShamanGuardFlag>& F : GuardFlags) if (AShamanGuardFlag* G = F.Get()) Out.Add(G);
	return Out;
}

AShamanGuardFlag* AShamanPlayerController::PickGuardFlag(const FVector2D& ScreenPos) const
{
	AShamanGuardFlag* Best = nullptr;
	float BestD = TNumericLimits<float>::Max();
	for (const TWeakObjectPtr<AShamanGuardFlag>& W : GuardFlags)
	{
		AShamanGuardFlag* F = W.Get();
		if (!F || !IsOnVisibleSide(F->GetActorLocation())) continue;
		FVector2D Base, Top;
		const FVector Up = FShamanSpace::GetUp(this, F->GetActorLocation());
		if (!ProjectWorldLocationToScreen(F->GetActorLocation(), Base, false) || !ProjectWorldLocationToScreen(F->GetActorLocation() + Up * F->Height, Top, false)) continue;
		const float D = FShamanSelectionRules::DistanceToSegment(ScreenPos, Base, Top);
		if (D <= SelectionSettings.FlagPickRadiusPx + 0.15f * FVector2D::Distance(Base, Top) && D < BestD) { BestD = D; Best = F; }
	}
	return Best;
}

AResourceNode* AShamanPlayerController::PickResourceNode(const FVector2D& ScreenPos) const
{
	FVector Origin, Dir;
	if (!DeprojectScreenPositionToWorld(ScreenPos.X, ScreenPos.Y, Origin, Dir)) return nullptr;
	FHitResult Hit;
	FCollisionQueryParams Params(TEXT("ShamanRTSPickResource"), true, GetPawn());
	if (!GetWorld()->LineTraceSingleByChannel(Hit, Origin, Origin + Dir * 500000.f, ECC_Visibility, Params)) return nullptr;
	AResourceNode* Node = Cast<AResourceNode>(Hit.GetActor());
	return (Node && !Node->IsPendingKillPending()) ? Node : nullptr;
}

AMonumentActor* AShamanPlayerController::PickMonument(const FVector2D& ScreenPos) const
{
	FVector Origin, Dir;
	if (!DeprojectScreenPositionToWorld(ScreenPos.X, ScreenPos.Y, Origin, Dir)) return nullptr;
	FHitResult Hit;
	FCollisionQueryParams Params(TEXT("ShamanRTSPickMonument"), true, GetPawn());
	return GetWorld()->LineTraceSingleByChannel(Hit, Origin, Origin + Dir * 500000.f, ECC_Visibility, Params) ? Cast<AMonumentActor>(Hit.GetActor()) : nullptr;
}

bool AShamanPlayerController::CommandWorship(const TArray<AShamanUnitBase*>& Units, AMonumentActor* Monument)
{
	AShamanCharacter* S = Cast<AShamanCharacter>(GetPawn());
	if (!S || !S->IsAlive() || !Units.Contains(S) || !IsValid(Monument) || !Monument->HasGiftFor(S)) return false;
	if (S->GetWorshipped() == Monument) return true;
	const FVector At = Monument->GetActorLocation();
	FVector Goal = At + FShamanSpace::HorizontalDirection(this, At, S->GetActorLocation()) * 240.f;
	FShamanSpace::ProjectToGround(this, Goal, Goal);
	StartShamanMove(Goal);
	ShamanMoveGoal = Goal;
	ShamanWorshipGoal = Monument;
	MarkCommand(Goal, false);
	UE_LOG(LogShaman, Log, TEXT("[Command] the Shaman goes to worship %s"), *Monument->GetDisplayName().ToString());
	return true;
}

int32 AShamanPlayerController::CommandGatherIncense(const TArray<AShamanUnitBase*>& Units, AMonumentActor* Monument)
{
	return IsValid(Monument) && Monument->MakesIncense() ? OrderGather(Units, EResourceType::Incense, Monument) : 0;
}

int32 AShamanPlayerController::CommandGather(const TArray<AShamanUnitBase*>& Units, AResourceNode* Node)
{
	if (!Node || Node->IsPendingKillPending()) return 0;
	if (Node->GetResourceType() == EResourceType::Incense && !Node->IsPile())
		if (AMonumentActor* Monument = AMonumentActor::FindFor(this, Node->GetActorLocation()))
			if (Monument->MakesIncense()) return CommandGatherIncense(Units, Monument);
	return OrderGather(Units, Node->GetResourceType(), Node);
}

int32 AShamanPlayerController::OrderGather(const TArray<AShamanUnitBase*>& Units, EResourceType Type, AActor* Node)
{
	RefreshPlayerTribe();
	const int32 Tribe = GetPlayerTribe();
	UTribeSubsystem* Tribes = GetWorld() ? GetWorld()->GetSubsystem<UTribeSubsystem>() : nullptr;
	UTribeComponent* TC = Tribes ? Tribes->GetTribeComponent(Tribe) : nullptr;
	const FGameplayTag Tag = FGatherRules::TagForResource(Type);
	if (!TC || !Tag.IsValid())
	{
		UE_LOG(LogShaman, Log, TEXT("[Command] gather: no tribe or Task.Gather tag missing (Config/DefaultGameplayTags.ini)"));
		return 0;
	}
	int32 Ordered = 0, Skipped = 0;
	for (AShamanUnitBase* U : Units)
	{
		if (!FShamanSelectionRules::IsSelectable(U, Tribe) || U->IsShaman()) continue;
		UTribeMemberComponent* M = U->TribeMember;
		if (U->GetRow().Role != EUnitRole::Brave || !M) { ++Skipped; continue; } // Populous: only Braves gather
		if (M->HasTask()) TC->CancelTask(M->GetCurrentTaskId(), TEXT("PlayerCommand"));
		const int32 Id = TC->CreateTask(Tag, ETribeTaskPriority::High, Node, Node->GetActorLocation(), true, TEXT("PlayerCommand"));
		const bool bTask = Id != INDEX_NONE && TC->AssignTask(Id, M) && TC->StartTask(Id);
		FTribeTask T;
		if (!bTask && Id != INDEX_NONE && TC->GetTask(Id, T) && T.IsOpen()) TC->CancelTask(Id, TEXT("PlayerCommandRefused"));
		if (!bTask) { ++Skipped; continue; }
		// When the gathering ends (nothing left nearby) the Brave stays by the last node instead of wandering home.
		U->SetOrder(EFollowerOrder::HoldPosition, Node->GetActorLocation());
		++Ordered;
	}
	MarkCommand(Node->GetActorLocation(), false);
	UE_LOG(LogShaman, Log, TEXT("[Command] gather %s at %s: %d Brave(s)%s"), FGatherRules::ResourceName(Type), *Node->GetName(),
		Ordered, Skipped > 0 ? *FString::Printf(TEXT(", %d skipped (only available Braves gather)"), Skipped) : TEXT(""));
	return Ordered;
}

AActor* AShamanPlayerController::PickOwnBuilding(const FVector2D& ScreenPos) const
{
	ABuildingActor* B = PickBuilding(ScreenPos);
	return (B && B->GetTribeId() == GetPlayerTribe()) ? B : nullptr;
}

AShamanSacredGround* AShamanPlayerController::PickSacredGround(const FVector2D& ScreenPos) const
{
	FVector Origin, Dir;
	if (!DeprojectScreenPositionToWorld(ScreenPos.X, ScreenPos.Y, Origin, Dir)) return nullptr;
	FHitResult Hit;
	FCollisionQueryParams Params(TEXT("ShamanRTSPickSacredGround"), true, GetPawn());
	if (!GetWorld()->LineTraceSingleByChannel(Hit, Origin, Origin + Dir * 500000.f, ECC_Visibility, Params)) return nullptr;
	return Cast<AShamanSacredGround>(Hit.GetActor());
}

ABuildingActor* AShamanPlayerController::PickBuilding(const FVector2D& ScreenPos) const
{
	FVector Origin, Dir;
	if (!DeprojectScreenPositionToWorld(ScreenPos.X, ScreenPos.Y, Origin, Dir)) return nullptr;
	FHitResult Hit;
	FCollisionQueryParams Params(TEXT("ShamanRTSPickBuilding"), true, GetPawn());
	if (!GetWorld()->LineTraceSingleByChannel(Hit, Origin, Origin + Dir * 500000.f, ECC_Visibility, Params)) return nullptr;
	if (ABuildingActor* B = Cast<ABuildingActor>(Hit.GetActor())) return B;
	if (Hit.GetActor() && Hit.GetActor()->IsA<AResourceNode>()) return nullptr;
	// Nothing of a planned building stands yet: its footprint on the ground is what one points at.
	const UShamanConstructionSubsystem* Construction = UShamanConstructionSubsystem::Get(this);
	return Construction ? Construction->FindPlannedSiteAt(Hit.ImpactPoint) : nullptr;
}

void AShamanPlayerController::OnGuardShamanPressed()
{
	if (!Selection) return;
	RefreshPlayerTribe();
	const TArray<AShamanUnitBase*> Units = Selection->GetSelectedUnits();
	if (Units.Num() == 0) { UE_LOG(LogShaman, Log, TEXT("[Command] G: select followers first")); return; }
	CloseRoute();
	CommandGuardShaman(Units);
}

void AShamanPlayerController::OnPlaceFlagPressed()
{
	float X = 0.f, Y = 0.f;
	if (!GetMousePosition(X, Y)) return;
	const FVector2D Mouse(X, Y);
	if (const AShamanHUD* HUD = Cast<AShamanHUD>(GetHUD()))
		if (HUD->IsOverPanel(Mouse)) return;
	FVector Ground;
	if (!GetGroundUnderScreen(Mouse, Ground)) { UE_LOG(LogShaman, Log, TEXT("[Flag] no ground under the cursor")); return; }
	PlaceGuardFlag(Ground);
}

void AShamanPlayerController::OnRemoveFlagPressed()
{
	float X = 0.f, Y = 0.f;
	if (!GetMousePosition(X, Y)) return;
	if (AShamanGuardFlag* Flag = PickGuardFlag(FVector2D(X, Y))) { RemoveGuardFlag(Flag); return; }
	ABuildingActor* Site = Cast<ABuildingActor>(PickOwnBuilding(FVector2D(X, Y)));
	if (Site && Site->IsUnderConstruction()) { CancelOwnSite(Site); return; }
	if (Site && Site->CancelUpgrade()) return;
	UE_LOG(LogShaman, Log, TEXT("[Flag] Delete: point at one of your flags, construction sites or buildings being upgraded to call it off"));
}

// ---- Construction (Slice 3 milestone 3.2) ----------------------------------------------------------------------------

void AShamanPlayerController::OnBuildPressed()
{
	if (Mode != EShamanControlMode::RTS) return;
	CyclePlacement();
}

void AShamanPlayerController::CyclePlacement()
{
	const UShamanConstructionSubsystem* Construction = UShamanConstructionSubsystem::Get(this);
	TArray<FName> Ids = Construction ? Construction->GetBuildableIds() : TArray<FName>();
	Ids.RemoveAll([this](const FName& Id) { return IsBuildingLocked(Id); });
	if (Ids.Num() == 0)
	{
		UE_LOG(LogShaman, Log, TEXT("[Build] nothing can be built (no bPlayerBuildable rows: reimport Content/Data/Buildings.csv)"));
		CancelPlacement();
		return;
	}
	BeginPlacement(Ids[(Ids.IndexOfByKey(PlacingId) + 1) % Ids.Num()]); // INDEX_NONE + 1 = the first one
}

void AShamanPlayerController::BeginPlacement(FName BuildingId)
{
	if (BuildingId == PlacingId) { CancelPlacement(); return; }
	if (IsBuildingLocked(BuildingId)) return;
	DisarmSpell();
	PlacingId = BuildingId;
	if (AShamanHUD* HUD = Cast<AShamanHUD>(GetHUD())) HUD->OpenTab(EShamanPanelTab::Buildings, false);
	CancelSelectGesture();
	UpdatePlacementPreview();
	const FBuildingRow* Row = UShamanConstructionSubsystem::FindBuildingRow(this, PlacingId);
	UE_LOG(LogShaman, Log, TEXT("[Build] placing %s (%s). LMB place, Shift+LMB place more, B next building, RMB / Backspace stop."),
		*PlacingId.ToString(), Row ? *Row->Cost.ToString() : TEXT("?"));
}

bool AShamanPlayerController::IsBuildingLocked(FName BuildingId) const
{
	const UTribeSubsystem* Tribes = GetWorld()->GetSubsystem<UTribeSubsystem>();
	return Tribes && Tribes->GetMaxBuildingLevel(GetPlayerTribe(), BuildingId) <= 0;
}

void AShamanPlayerController::CancelPlacement()
{
	PlacingId = NAME_None;
	PlacementPreview = FPlacementCheck();
	ShowPlacementMarker(false);
}

void AShamanPlayerController::UpdatePlacementPreview()
{
	const UShamanConstructionSubsystem* Construction = UShamanConstructionSubsystem::Get(this);
	float X = 0.f, Y = 0.f;
	FVector Ground;
	const AShamanHUD* HUD = Cast<AShamanHUD>(GetHUD());
	if (!Construction || !GetMousePosition(X, Y) || (HUD && HUD->IsOverPanel(FVector2D(X, Y))) || !GetGroundUnderScreen(FVector2D(X, Y), Ground))
	{
		PlacementPreview = FPlacementCheck();
		ShowPlacementMarker(false);
		return;
	}
	PlacementPreview = Construction->CheckPlacement(GetPlayerTribe(), PlacingId, Ground, GetPlacementYaw());
	ShowPlacementMarker(true);
}

float AShamanPlayerController::GetPlacementYaw() const
{
	// Face the camera's view direction (flat worlds: yaw only), so the long side of a house faces the player.
	return PlayerCameraManager ? PlayerCameraManager->GetCameraRotation().Yaw : 0.f;
}

void AShamanPlayerController::ShowPlacementMarker(bool bShow)
{
	const FBuildingRow* Row = bShow ? UShamanConstructionSubsystem::FindBuildingRow(this, PlacingId) : nullptr;
	if (!Row || PlacementPreview.Result == EPlacementResult::NoGround)
	{
		if (PlacementMarker) PlacementMarker->SetActorHiddenInGame(true);
		return;
	}
	UProceduralMeshComponent* Shape = PlacementMarker ? Cast<UProceduralMeshComponent>(PlacementMarker->GetRootComponent()) : nullptr;
	if (!Shape)
	{
		FActorSpawnParameters P;
		P.ObjectFlags |= RF_Transient;
		PlacementMarker = GetWorld()->SpawnActor<AActor>(P);
		if (!PlacementMarker) return;
		Shape = NewObject<UProceduralMeshComponent>(PlacementMarker);
		Shape->SetMobility(EComponentMobility::Movable);
		Shape->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Shape->SetCanEverAffectNavigation(false);
		Shape->SetCastShadow(false);
		PlacementMarker->SetRootComponent(Shape);
		Shape->RegisterComponent();
	}
	PlacementMarker->SetActorHiddenInGame(false);
	PlacementMarker->SetActorLocation(PlacementPreview.Ground);
	const FVector Forward = FShamanSpace::UprightRotation(this, PlacementPreview.Ground, FRotator(0.f, GetPlacementYaw(), 0.f).Vector()).Vector();
	FBuildingFootprint::Of(*Row, PlacementPreview.Ground, Forward).Drape(Shape, PlacementPreview.IsOk() ? FLinearColor(1.f, 1.f, 1.f, 0.8f) : FLinearColor(1.f, 0.06f, 0.03f, 0.8f));
}

ABuildingActor* AShamanPlayerController::CommandPlaceBuilding(const FVector& Ground, const TArray<AShamanUnitBase*>& Units)
{
	UShamanConstructionSubsystem* Construction = UShamanConstructionSubsystem::Get(this);
	if (!Construction || PlacingId.IsNone()) return nullptr;
	RefreshPlayerTribe();
	const float Yaw = GetPlacementYaw();
	FPlacementCheck Check;
	ABuildingActor* Site = Construction->PlaceSite(GetPlayerTribe(), PlacingId, Ground, Yaw, Check);
	PlacementPreview = Check;
	if (!Site) return nullptr;
	MarkCommand(Check.Ground, false);
	CommandBuild(Units, Site); // idle Braves nearby join by themselves (ABuildingActor::CallNearbyBraves)
	return Site;
}

int32 AShamanPlayerController::CommandBuild(const TArray<AShamanUnitBase*>& Units, ABuildingActor* Building)
{
	UShamanConstructionSubsystem* Construction = UShamanConstructionSubsystem::Get(this);
	if (!Construction || !Building || Building->GetTribeId() != GetPlayerTribe()) return 0;
	TArray<UTribeMemberComponent*> Members;
	for (AShamanUnitBase* U : Units)
		if (FShamanSelectionRules::IsSelectable(U, GetPlayerTribe()) && !U->IsShaman() && U->TribeMember) Members.Add(U->TribeMember);
	if (Members.Num() == 0) return 0;
	const int32 N = Construction->AssignBuilders(Building, Members, TEXT("PlayerCommand"));
	// When the work ends the Braves wait beside the building instead of wandering home.
	for (AShamanUnitBase* U : Units)
		if (U && U->TribeMember && Members.Contains(U->TribeMember) && U->TribeMember->HasTask())
			U->SetOrder(EFollowerOrder::HoldPosition, Building->GetActorLocation());
	MarkCommand(Building->GetActorLocation(), false);
	return N;
}

int32 AShamanPlayerController::CommandTrain(const TArray<AShamanUnitBase*>& Units, ABuildingActor* Building)
{
	UShamanTrainingSubsystem* Training = UShamanTrainingSubsystem::Get(this);
	if (!Training || !Building || Building->GetTribeId() != GetPlayerTribe() || !Building->IsTrainingBuilding()) return 0;
	TArray<UTribeMemberComponent*> Members;
	for (AShamanUnitBase* U : Units)
		if (FShamanSelectionRules::IsSelectable(U, GetPlayerTribe()) && U->TribeMember && Building->CheckTrainee(U->TribeMember).IsNone())
			Members.Add(U->TribeMember);
	if (Members.Num() == 0) return 0; // no Braves selected: the caller falls back to guarding the building
	const int32 N = Training->AssignTrainees(Building, Members, TEXT("PlayerCommand"));
	// Once trained they wait beside the building (where they went in) instead of wandering home.
	for (AShamanUnitBase* U : Units)
		if (U && U->TribeMember && Members.Contains(U->TribeMember) && U->TribeMember->HasTask())
			U->SetOrder(EFollowerOrder::HoldPosition, Building->GetActorLocation());
	MarkCommand(Building->GetActorLocation(), false);
	return N;
}

int32 AShamanPlayerController::CommandLiveIn(const TArray<AShamanUnitBase*>& Units, ABuildingActor* House)
{
	UShamanPopulationSubsystem* Population = UShamanPopulationSubsystem::Get(this);
	if (!Population || !House || House->GetTribeId() != GetPlayerTribe() || !House->IsHouse()) return 0;
	TArray<UTribeMemberComponent*> Members;
	for (AShamanUnitBase* U : Units)
		if (FShamanSelectionRules::IsSelectable(U, GetPlayerTribe()) && !U->IsShaman() && U->TribeMember) Members.Add(U->TribeMember);
	const int32 N = Population->AssignHome(House, Members, TEXT("PlayerCommand"));
	if (N > 0) MarkCommand(House->GetActorLocation(), false);
	return N;
}

int32 AShamanPlayerController::CommandPray(const TArray<AShamanUnitBase*>& Units, AShamanSacredGround* Ground)
{
	RefreshPlayerTribe();
	if (!Ground || Ground->IsPendingKillPending()) return 0;
	TArray<UTribeMemberComponent*> Members;
	for (AShamanUnitBase* U : Units)
		if (FShamanSelectionRules::IsSelectable(U, GetPlayerTribe()) && !U->IsShaman() && U->TribeMember) Members.Add(U->TribeMember);
	const int32 N = Ground->SendToPray(Members, TEXT("PlayerCommand"));
	if (N == 0) return 0;
	// Afterwards they wait beside the circle.
	for (AShamanUnitBase* U : Units)
		if (U && U->TribeMember && Members.Contains(U->TribeMember) && U->TribeMember->HasTask() && Ground->IsPraying(U->TribeMember))
			U->SetOrder(EFollowerOrder::HoldPosition, Ground->GetPrayerSpot(U->TribeMember));
	MarkCommand(Ground->GetActorLocation(), false);
	return N;
}

int32 AShamanPlayerController::CommandAttack(const TArray<AShamanUnitBase*>& Units, ABuildingActor* Building)
{
	RefreshPlayerTribe();
	if (!Building || Building->IsPendingKillPending() || !Building->IsAlive() || Building->IsInvulnerable()
		|| !FShamanTargetRules::AreHostile(GetPlayerTribe(), Building->GetTribeId())) return 0;
	const TArray<AShamanUnitBase*> Ordered = TakeBravesForOrder(Units);
	for (AShamanUnitBase* U : Ordered) U->SetAttackOrder(Building);
	if (Ordered.Num() > 0) MarkCommand(Building->GetActorLocation(), false);
	UE_LOG(LogShaman, Log, TEXT("[Command] attack %s: %d follower(s)"), *Building->GetName(), Ordered.Num());
	return Ordered.Num();
}

int32 AShamanPlayerController::CommandCallOut(ABuildingActor* House)
{
	UShamanPopulationSubsystem* Population = UShamanPopulationSubsystem::Get(this);
	if (!Population || !House || House->GetTribeId() != GetPlayerTribe()) return 0;
	const TArray<AShamanUnitBase*> Out = Population->CallOut(House, TEXT("PlayerCommand"));
	if (Out.Num() > 0 && Selection) Selection->SelectUnits(Out, false);
	return Out.Num();
}

void AShamanPlayerController::OnCallOutPressed()
{
	float X = 0.f, Y = 0.f;
	if (Mode != EShamanControlMode::RTS || !GetMousePosition(X, Y)) return;
	RefreshPlayerTribe();
	if (CommandCallOut(Cast<ABuildingActor>(PickOwnBuilding(FVector2D(X, Y)))) == 0)
		UE_LOG(LogShaman, Log, TEXT("[Command] C: point at one of your houses to call its residents out"));
}

bool AShamanPlayerController::CommandUpgrade(const TArray<AShamanUnitBase*>& Units, ABuildingActor* Building)
{
	RefreshPlayerTribe();
	if (!Building || Building->GetTribeId() != GetPlayerTribe() || (!Building->IsUpgradeOrdered() && !Building->OrderUpgrade())) return false;
	TArray<AShamanUnitBase*> Braves;
	for (AShamanUnitBase* U : Units) if (IsValid(U) && U->GetRow().Role == EUnitRole::Brave) Braves.Add(U);
	if (Braves.Num() > 0) CommandBuild(Braves, Building);
	else MarkCommand(Building->GetActorLocation(), false);
	return true;
}

// ---- Boats ---------------------------------------------------------------------------------------------------------------

void AShamanPlayerController::OnVehiclePressed()
{
	if (Mode != EShamanControlMode::RTS) return;
	if (!CommandVehicle(Selection ? Selection->GetSelectedUnits() : TArray<AShamanUnitBase*>(), GetHoveredBuilding()))
		UE_LOG(LogShaman, Log, TEXT("[Command] V: point at one of your Boat Huts that isn't busy to have a boat built"));
}

bool AShamanPlayerController::CommandVehicle(const TArray<AShamanUnitBase*>& Units, ABuildingActor* Building)
{
	RefreshPlayerTribe();
	if (!Building || Building->GetTribeId() != GetPlayerTribe() || (!Building->IsVehicleOrdered() && !Building->OrderVehicle())) return false;
	TArray<AShamanUnitBase*> Braves;
	for (AShamanUnitBase* U : Units) if (IsValid(U) && U->GetRow().Role == EUnitRole::Brave) Braves.Add(U);
	if (Braves.Num() > 0) CommandBuild(Braves, Building);
	else MarkCommand(Building->GetActorLocation(), false);
	return true;
}

int32 AShamanPlayerController::SailWith(const TArray<AShamanUnitBase*>& Units, const FVector& Where)
{
	RefreshPlayerTribe();
	TArray<AShamanVehicle*> Boats;
	for (AShamanUnitBase* U : Units)
		if (FShamanSelectionRules::IsSelectable(U, GetPlayerTribe()) && U->GetVehicle() && U->GetVehicle()->GetTribeId() == GetPlayerTribe()) Boats.AddUnique(U->GetVehicle());
	int32 Sailing = 0;
	for (AShamanVehicle* B : Boats) Sailing += B->SailTo(Where) ? 1 : 0;
	return Sailing;
}

int32 AShamanPlayerController::CommandHover(const TArray<AShamanUnitBase*>& Units, const FVector& Where)
{
	RefreshPlayerTribe();
	TArray<AShamanVehicle*> Going;
	for (AShamanUnitBase* U : Units)
	{
		AShamanVehicle* Balloon = FShamanSelectionRules::IsSelectable(U, GetPlayerTribe()) ? U->GetVehicle() : nullptr;
		if (!Balloon || !Balloon->Flies() || Balloon->GetTribeId() != GetPlayerTribe()) continue;
		if (!Going.Contains(Balloon) && Balloon->SailTo(Where, true)) Going.Add(Balloon);
		if (U->IsShaman()) StopShamanMove(TEXT("flies"));
		else if (TakeBravesForOrder({ U }).Num() > 0) U->SetVehicleOrder(Balloon);
	}
	if (Going.Num() > 0) MarkCommand(Where, false);
	return Going.Num();
}

int32 AShamanPlayerController::CommandBoard(const TArray<AShamanUnitBase*>& Units, AShamanVehicle* Boat)
{
	RefreshPlayerTribe();
	const int32 Tribe = GetPlayerTribe();
	if (!IsValid(Boat) || !Boat->IsAlive()) return 0;
	const FVector At = Boat->GetActorLocation();
	TArray<AShamanUnitBase*> Ashore;
	int32 Ordered = 0;
	for (AShamanUnitBase* U : Units)
	{
		if (!FShamanSelectionRules::IsSelectable(U, Tribe) || U->IsIllusion() || (U->IsShaman() && U != GetPawn())) continue;
		if (U->GetVehicle() == Boat) // on it already: stays
		{
			if (U->IsShaman()) StopShamanMove(TEXT("stays aboard"));
			else if (TakeBravesForOrder({ U }).Num() > 0) U->SetVehicleOrder(Boat);
		}
		else if (AShamanVehicle* Other = U->GetVehicle(); Other && (Other->Flies() || Boat->Flies())) // comes down or puts in near it, and they walk over
		{
			FVector Beside = At;
			Boat->FindLanding(Beside); // the shore, for a boat
			if (!Other->SailTo(Beside)) continue;
			if (Boat->IsAirborne() && Boat->GetCrew().Num() > 0) Boat->SailTo(At);
			if (U->IsShaman()) { StartShamanMove(Beside); ShamanBoatGoal = Boat; }
			else if (TakeBravesForOrder({ U }).Num() > 0) U->SetVehicleOrder(Boat);
			++Ordered;
		}
		else if (Other)
		{
			if (Other->GetTarget() == Boat || Other->Attack(Boat, EVehicleOrder::Board)) ++Ordered; // they take it from theirs
		}
		else Ashore.AddUnique(U);
	}
	Ashore.Sort([&](const AShamanUnitBase& A, const AShamanUnitBase& B)
	{
		if (A.IsShaman() != B.IsShaman()) return A.IsShaman();
		return FShamanSpace::HorizontalDistance(this, A.GetActorLocation(), At) < FShamanSpace::HorizontalDistance(this, B.GetActorLocation(), At);
	});
	if (Ashore.Num() > 0 && !Boat->HasPlaceFor(Ashore[0]))
	{
		UE_LOG(LogShaman, Log, TEXT("[Command] no place aboard %s"), *Boat->GetName());
		return Ordered;
	}
	Ashore.SetNum(FMath::Min(Ashore.Num(), Boat->GetCapacity() - Boat->GetAboard().Num()));
	FVector Shore;
	if (Ashore.Num() > 0 && Boat->GetCrew().Num() > 0 && Boat->GetTribeId() == Tribe && !Boat->FindLanding(Shore)) Boat->SailTo(Ashore[0]->GetActorLocation()); // out at sea: it comes
	for (AShamanUnitBase* U : Ashore)
	{
		if (!U->IsShaman())
		{
			if (TakeBravesForOrder({ U }).Num() > 0) { U->SetVehicleOrder(Boat); ++Ordered; }
			continue;
		}
		++Ordered;
		if (Boat->IsInBoardingReach(U) && !Boat->IsBusy()) { StopShamanMove(TEXT("at the boat")); U->LeaveTower(); U->EnterVehicle(Boat); continue; }
		const FVector Here = U->GetActorLocation();
		if (!Boat->FindLanding(Shore, &Here)) Shore = At;
		StartShamanMove(Shore);
		ShamanBoatGoal = Boat;
	}
	MarkCommand(At, false);
	UE_LOG(LogShaman, Log, TEXT("[Command] %d board %s"), Ordered, *Boat->GetName());
	return Ordered;
}

int32 AShamanPlayerController::CommandAttackVehicle(const TArray<AShamanUnitBase*>& Units, AShamanVehicle* Enemy, bool bBoard)
{
	RefreshPlayerTribe();
	if (!IsValid(Enemy)) return 0;
	TArray<AShamanVehicle*> Boats;
	for (AShamanUnitBase* U : Units)
		if (FShamanSelectionRules::IsSelectable(U, GetPlayerTribe()) && U->GetVehicle() && U->GetVehicle()->GetTribeId() == GetPlayerTribe())
		{
			Boats.AddUnique(U->GetVehicle());
			if (U->IsShaman()) StopShamanMove(TEXT("sails"));
			else if (TakeBravesForOrder({ U }).Num() > 0) U->SetVehicleOrder(U->GetVehicle());
		}
	int32 Going = 0;
	for (AShamanVehicle* B : Boats)
		Going += B->Attack(Enemy, bBoard && B->CanBoard(Enemy) ? EVehicleOrder::Board : B->GetUsualAttack(Enemy)) ? 1 : 0;
	if (Going > 0) MarkCommand(Enemy->GetActorLocation(), false);
	return Going;
}

AShamanVehicle* AShamanPlayerController::PickVehicle(const FVector2D& ScreenPos) const
{
	FVector Origin, Dir;
	if (!DeprojectScreenPositionToWorld(ScreenPos.X, ScreenPos.Y, Origin, Dir)) return nullptr;
	FHitResult Hit;
	FCollisionQueryParams Params(TEXT("ShamanRTSPickBoat"), true, GetPawn());
	if (GetWorld()->LineTraceSingleByChannel(Hit, Origin, Origin + Dir * 500000.f, ECC_Visibility, Params))
	{
		if (AShamanVehicle* Boat = Cast<AShamanVehicle>(Hit.GetActor())) return Boat->IsAlive() ? Boat : nullptr;
		if (const AShamanUnitBase* U = Cast<AShamanUnitBase>(Hit.GetActor())) if (U->GetVehicle()) return U->GetVehicle();
	}
	// Near enough on the screen: from far off a boat is small.
	AShamanVehicle* Best = nullptr;
	float BestD = 26.f;
	for (TActorIterator<AShamanVehicle> It(GetWorld()); It; ++It)
	{
		FVector2D S;
		if (!IsValid(*It) || !It->IsAlive() || !IsOnVisibleSide(It->GetActorLocation()) || !ProjectWorldLocationToScreen(It->GetActorLocation(), S, false)) continue;
		const float D = FVector2D::Distance(S, ScreenPos);
		if (D < BestD) { BestD = D; Best = *It; }
	}
	return Best;
}

AShamanVehicle* AShamanPlayerController::GetHoveredVehicle() const
{
	float X = 0.f, Y = 0.f;
	if (Mode != EShamanControlMode::RTS || IsPlacing() || IsCastingSpell() || !GetMousePosition(X, Y)) return nullptr;
	const AShamanHUD* HUD = Cast<AShamanHUD>(GetHUD());
	return HUD && HUD->IsOverPanel(FVector2D(X, Y)) ? nullptr : PickVehicle(FVector2D(X, Y));
}

ABuildingActor* AShamanPlayerController::GetHoveredBuilding() const
{
	float X = 0.f, Y = 0.f;
	if (Mode != EShamanControlMode::RTS || IsPlacing() || IsCastingSpell() || !GetMousePosition(X, Y)) return nullptr;
	const AShamanHUD* HUD = Cast<AShamanHUD>(GetHUD());
	return HUD && HUD->IsOverPanel(FVector2D(X, Y)) ? nullptr : Cast<ABuildingActor>(PickOwnBuilding(FVector2D(X, Y)));
}

AMonumentActor* AShamanPlayerController::GetHoveredMonument() const
{
	float X = 0.f, Y = 0.f;
	if (Mode != EShamanControlMode::RTS || IsPlacing() || IsCastingSpell() || !GetMousePosition(X, Y)) return nullptr;
	const AShamanHUD* HUD = Cast<AShamanHUD>(GetHUD());
	return HUD && HUD->IsOverPanel(FVector2D(X, Y)) ? nullptr : PickMonument(FVector2D(X, Y));
}

void AShamanPlayerController::OnUpgradePressed()
{
	RefreshPlayerTribe();
	if (!CommandUpgrade(Selection ? Selection->GetSelectedUnits() : TArray<AShamanUnitBase*>(), GetHoveredBuilding()))
		UE_LOG(LogShaman, Log, TEXT("[Upgrade] U: point at one of your buildings that has a level to order"));
}

bool AShamanPlayerController::CancelOwnSite(ABuildingActor* Site)
{
	UShamanConstructionSubsystem* Construction = UShamanConstructionSubsystem::Get(this);
	if (!Construction || !Site || Site->GetTribeId() != GetPlayerTribe()) return false;
	return Construction->CancelSite(Site);
}
