#pragma once
#include "CoreMinimal.h"
#include "Characters/ShamanUnitBase.h"
#include "ShamanCharacter.generated.h"

class AMonumentActor;
class USpringArmComponent;
class UCameraComponent;
class USpellComponent;
class UProgressionComponent;
class UTribeComponent;
class USpellEffectDispatcherComponent;
class UEnhancedInputComponent;
struct FInputActionValue;

/**
 * The Shaman: a unit with spells, a third-person camera and player input. Enemy Shamans are the same class
 * driven by AShamanUnitAIController, so player and AI share one spell framework (spec section 9).
 */
UCLASS()
class SHAMAN_API AShamanCharacter : public AShamanUnitBase
{
	GENERATED_BODY()
public:
	AShamanCharacter(const FObjectInitializer& ObjectInitializer);

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly) USpringArmComponent* CameraBoom;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly) UCameraComponent* FollowCamera;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly) USpellComponent* Spells;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly) UProgressionComponent* Progression;
	/** The tribe this Shaman leads: follower roster + population capacity (Convert milestone). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly) UTribeComponent* Tribe;
	/** Routes non-projectile spell EffectIds (ConvertWildmen, ...) to their effects. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly) USpellEffectDispatcherComponent* EffectDispatcher;

	UPROPERTY(EditAnywhere, BlueprintReadWrite) float BaseTurnRate = 60.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float BaseLookUpRate = 60.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float AimTraceDistance = 12000.f;
	/** Spells aimed at units: the crosshair may miss a body by this much. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float UnitAimRadius = 30.f;

	/** Faces the aim point then casts through the shared USpellComponent. Used by input and AI. */
	UFUNCTION(BlueprintCallable) bool TryCastSpell(FName SpellId, FVector AimPoint);
	UFUNCTION(BlueprintCallable) FName GetSelectedSpellId() const;
	UFUNCTION(BlueprintCallable) FVector GetAimPoint() const { return TraceAim(AimTraceDistance); }
	/** The same, looking no further than Distance. */
	FVector TraceAim(float Distance) const;
	static constexpr float GlobalAimDistance = 60000.f; // across the whole map
	/** Where SpellId lands when cast now: GetAimPoint, or for a spell aimed at units (Lightning) the unit under the crosshair. */
	UFUNCTION(BlueprintCallable) FVector GetSpellAimPoint(FName SpellId) const;

	/** HUD helpers. */
	AActor* GetFocusedInteractable() const { return FocusedInteractable.Get(); }
	FText GetFocusText() const;
	ESpellCastResult GetLastCastFeedback(float& OutAge) const;
	int32 GetSelectedSpellIndex() const { return SelectedSpellIndex; }
	/** Makes a known spell the selected one (spell panel). Returns false (selection unchanged) if it is not known.
	 *  Selecting never casts. */
	UFUNCTION(BlueprintCallable) bool SelectSpell(FName SpellId);

	/**
	 * What the cast button does. A super spell is asked about first: the first press only marks it (GetSpellToConfirm), a
	 * second within ConfirmSeconds casts it. Everything else is cast at once. True if a spell was cast.
	 */
	bool PressCast(FName SpellId, const FVector& AimPoint);
	/** The super spell waiting for its second press; None when there is none. */
	FName GetSpellToConfirm() const;
	static constexpr double ConfirmSeconds = 4.0;

	// ---- Spells cast along a line (Fissure) ----
	/** How long a line SpellId is cast along; 0 for spells cast at a spot. */
	float GetLineLength(FName SpellId) const;
	/** Button down: the line starts here. False (with the usual feedback) when it can't be cast from there: only this first
	 *  spot has to be in range. */
	bool PressLine(FName SpellId, const FVector& Start);
	/** Button up: casts from the start toward this point (straight away from the Shaman if it was hardly dragged). */
	bool ReleaseLine(const FVector& Toward);
	void CancelLine() { LineSpell = NAME_None; }
	bool IsAimingLine() const { return !LineSpell.IsNone(); }
	/** The line being dragged toward this point, for the HUD. bOutOk: letting go now would cast it. */
	bool GetLinePreview(const FVector& Toward, FVector& OutStart, FVector& OutEnd, bool& bOutOk) const;

	// ---- Worship ----
	/** She worships it, standing still beside it, until it has nothing more for her. Going away, another order or death ends
	 *  it; what she has done so far stays. False if it has nothing for her or is out of reach. */
	bool StartWorship(AMonumentActor* Monument);
	void StopWorship() { Worshipped = nullptr; }
	AMonumentActor* GetWorshipped() const;
	/** From her to the monument's middle. */
	static constexpr float WorshipReach = 450.f;

	virtual void Reincarnate(const FVector& Location, const FRotator& Rotation) override;
	// IShamanSaveable (F2): adds the selected spell (by id, so a reordered spellbook keeps the same spell).
	virtual void SerializeSaveState(FArchive& Ar, FShamanSaveContext& Ctx) override;
	virtual void PostLoadSaveState(const FShamanSaveContext& Ctx) override;

	/** Console (playtests): ShamanLearnSpell Convert */
	UFUNCTION(Exec) void ShamanLearnSpell(FName SpellId);

	// ---- Spell panel slice: test cheats / fixtures (console, non-shipping playtests) ----
	/** CHEAT: learn every spell that can be learned permanently (rows with MaxCharges > 0) and fill all charges.
	 *  Spells without an effect yet show as "not implemented" (they still cannot be cast). */
	UFUNCTION(Exec) void ShamanUnlockAllSpells();
	/** Testing: gives this Shaman the god-tier spells (FSpellRow::bGodTier) with charges, or takes them away. */
	UFUNCTION(Exec) void ShamanGodSpells(bool bOn);
	static bool AreGodSpellsOn();
	/** Fill every permanent spell's charges to its maximum. */
	UFUNCTION(Exec) void ShamanFillSpellCharges();
	/** Locks the tribe's mana regeneration: "max", "min", a number per minute, or "off". */
	UFUNCTION(Exec) void ShamanLockManaRegen(const FString& Rate);
	/** Monument reward fixture: ShamanGrantTempCharges Convert 2 (same path a Stone Head uses). */
	UFUNCTION(Exec) void ShamanGrantTempCharges(FName SpellId, int32 Count);
	/** Map discovery fixture: ShamanSpellOnMap Convert - marks a spell as discoverable here ("?" until learned). */
	UFUNCTION(Exec) void ShamanSpellOnMap(FName SpellId);
	/** Toggle charging from the console (Shaman mode has no cursor for the panel). */
	UFUNCTION(Exec) void ShamanToggleCharging(FName SpellId);
	/** Logs the spellbook: charges, progress, charging, map availability, mana. */
	UFUNCTION(Exec) void ShamanSpellDump();

	/** True when this Shaman should use spell charges but the spell table has no charge columns (HUD warning). */
	bool IsSpellChargeDataMissing() const { return bChargeDataMissing; }

	/** Binds the Shaman-mode Enhanced Input actions (UShamanInputConfig) to this Shaman. Public for tests. */
	void BindShamanInput(UEnhancedInputComponent* Input);

protected:
	void GetAimView(FVector& OutLocation, FRotator& OutRotation) const;
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void SetupPlayerInputComponent(UInputComponent* Input) override;
	virtual void HandleDeath(AActor* Killer, AController* KillerController) override;

	void MoveForward(float V);
	void MoveRight(float V);
	void TurnAtRate(float V);
	void LookUpAtRate(float V);
	void InputTurn(float V);
	void InputLookUp(float V);
	/** Planet camera: boom uses an absolute rotation built from the radial up (control rotation is world-Z based). */
	void UpdatePlanetCamera();
	void ResetPlanetView();
	void InputCast();
	void InputCastReleased();
	void InputJump(); // climbs down when she is up a tower
	FName LineSpell;
	FVector LineStart = FVector::ZeroVector;
	void InputMelee();
	void InputInteract();
	void InputNextSpell();
	void InputPrevSpell();
	void InputRally();
	void OnMoveInput(const FInputActionValue& Value);
	void OnLookInput(const FInputActionValue& Value);
	void OnLookRateInput(const FInputActionValue& Value);
	void UpdateFocus();
	void UpdateWorship(float DeltaSeconds);
	TWeakObjectPtr<AMonumentActor> Worshipped;

	int32 SelectedSpellIndex = 0;
	/** Selected spell by id, so the selection survives spells being added / removed from KnownSpellIds. */
	FName SelectedSpellIdCache;
	FName LoadedSelectedSpellId; // save restore: applied once the spellbook is loaded
	void HandleSpellbookChanged(FName SpellId);
	void CacheSelectedSpell();
	bool bChargeDataMissing = false;
	TWeakObjectPtr<AActor> FocusedInteractable;
	double LastCastFeedbackTime = -100.0;
	FName ConfirmSpell;
	double ConfirmUntil = -1.0;
	ESpellCastResult LastCastFeedback = ESpellCastResult::Success;

	// Planet camera state (unused on flat worlds)
	bool bPlanetCamera = false;
	FVector PlanetViewForward = FVector::ForwardVector; // tangent, parallel-transported as the Shaman moves
	float PlanetViewPitch = -15.f;
	UPROPERTY(EditAnywhere, Category="Planet") float PlanetPitchMin = -80.f;
	UPROPERTY(EditAnywhere, Category="Planet") float PlanetPitchMax = 50.f;
};
