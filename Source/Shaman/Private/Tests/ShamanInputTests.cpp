#include "Misc/AutomationTest.h"
#include "Tests/ShamanTribeTestWorld.h"
#include "Player/ShamanInputConfig.h"
#include "Player/ShamanPlayerController.h"
#include "Characters/ShamanCharacter.h"
#include "SpellComponent.h"
#include "EnhancedInputComponent.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "InputModifiers.h"
#include "InputCoreTypes.h"

/**
 * F3 Enhanced Input:
 *  - LegacyMappings: every UE4 binding (DefaultInput.ini + the RTS layer + the controller layer) exists in the right
 *    mapping context, and a full key press produces the same value the legacy axis scale did. No extra mappings.
 *  - ModeContexts: RTS mode wants IMC_RTS + IMC_Global, Shaman mode IMC_Shaman + IMC_Global, and the controller
 *    switches with Enter.
 *  - Bindings: the Shaman and the controller bind every action to the same handler as before; executing a binding
 *    reaches it (next spell, mode toggle).
 */

using namespace ShamanTribeTestsPrivate;

#define SHAMAN_INPUT_TEST(Class, Name) \
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(Class, Name, EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

namespace
{
	struct FLegacyBinding
	{
		const UInputMappingContext* Context;
		const UInputAction* Action;
		FKey Key;
		FVector Expected; // value of the action for a full press of Key (X = right/turn, Y = forward/look up)
	};

	FInputActionValue Evaluate(const FEnhancedActionKeyMapping& M, EInputActionValueType Type)
	{
		FInputActionValue V(Type, FVector(1.f, 0.f, 0.f)); // a fully pressed key or a +1 axis
		for (const UInputModifier* Mod : M.Modifiers) if (Mod) V = Mod->ModifyRaw(nullptr, V, 0.f);
		return V;
	}

	bool HasBinding(const UEnhancedInputComponent* In, const UInputAction* Action, ETriggerEvent Event)
	{
		for (const TUniquePtr<FEnhancedInputActionEventBinding>& B : In->GetActionEventBindings())
			if (B && B->GetAction() == Action && B->GetTriggerEvent() == Event) return true;
		return false;
	}

	int32 Execute(const UEnhancedInputComponent* In, const UInputAction* Action, ETriggerEvent Event)
	{
		int32 N = 0;
		for (const TUniquePtr<FEnhancedInputActionEventBinding>& B : In->GetActionEventBindings())
			if (B && B->GetAction() == Action && B->GetTriggerEvent() == Event) { B->Execute(FInputActionInstance(Action)); ++N; }
		return N;
	}
}

SHAMAN_INPUT_TEST(FShamanInputLegacyMappingsTest, "Shaman.Input.LegacyMappings")
bool FShamanInputLegacyMappingsTest::RunTest(const FString& Parameters)
{
	const UShamanInputConfig* C = UShamanInputConfig::Get();
	if (!TestNotNull(TEXT("Input config"), C)) return false;
	for (const UInputAction* A : C->GetAllActions()) TestNotNull(TEXT("Every action exists"), A);

	const FVector Up(0, 1, 0), Down(0, -1, 0), R(1, 0, 0), L(-1, 0, 0), On(1, 0, 0);
	const UInputMappingContext* G = C->GlobalContext;
	const UInputMappingContext* S = C->ShamanContext;
	const UInputMappingContext* T = C->RTSContext;
	const TArray<FLegacyBinding> Legacy = {
		// Controller layer (both modes) and the Shaman's F3
		{ G, C->ToggleMode, EKeys::Enter, On }, { G, C->ToggleDebug, EKeys::F3, On },
		// DefaultInput.ini axes: MoveForward / MoveRight / Turn / LookUp (-1) / TurnRate / LookUpRate (-1)
		{ S, C->Move, EKeys::W, Up }, { S, C->Move, EKeys::S, Down }, { S, C->Move, EKeys::Gamepad_LeftY, Up },
		{ S, C->Move, EKeys::D, R }, { S, C->Move, EKeys::A, L }, { S, C->Move, EKeys::Gamepad_LeftX, R },
		{ S, C->Look, EKeys::MouseX, R }, { S, C->Look, EKeys::MouseY, Down },
		{ S, C->LookRate, EKeys::Gamepad_RightX, R }, { S, C->LookRate, EKeys::Gamepad_RightY, Down },
		// DefaultInput.ini actions
		{ S, C->Jump, EKeys::SpaceBar, On }, { S, C->Jump, EKeys::Gamepad_FaceButton_Bottom, On },
		{ S, C->CastSpell, EKeys::LeftMouseButton, On }, { S, C->CastSpell, EKeys::Gamepad_RightTrigger, On },
		{ S, C->Melee, EKeys::RightMouseButton, On }, { S, C->Melee, EKeys::F, On }, { S, C->Melee, EKeys::Gamepad_FaceButton_Left, On },
		{ S, C->Interact, EKeys::E, On }, { S, C->Interact, EKeys::Gamepad_FaceButton_Right, On },
		{ S, C->NextSpell, EKeys::MouseScrollUp, On }, { S, C->NextSpell, EKeys::Q, On }, { S, C->NextSpell, EKeys::Gamepad_RightShoulder, On },
		{ S, C->PrevSpell, EKeys::MouseScrollDown, On }, { S, C->PrevSpell, EKeys::Gamepad_LeftShoulder, On },
		{ S, C->RallyFollowers, EKeys::R, On }, { S, C->RallyFollowers, EKeys::Gamepad_FaceButton_Top, On },
		// The RTS layer's BindKey calls
		{ T, C->RTSSelect, EKeys::LeftMouseButton, On }, { T, C->RTSCommand, EKeys::RightMouseButton, On },
		{ T, C->RTSGuardShaman, EKeys::G, On }, { T, C->RTSPlaceFlag, EKeys::P, On }, { T, C->RTSRemoveFlag, EKeys::Delete, On },
		{ T, C->RTSOrbit, EKeys::MiddleMouseButton, On }, { T, C->RTSZoomIn, EKeys::MouseScrollUp, On },
		{ T, C->RTSZoomOut, EKeys::MouseScrollDown, On }, { T, C->RTSFocusSelection, EKeys::F, On },
		{ T, C->RTSFocusShaman, EKeys::Home, On }, { T, C->RTSClearSelection, EKeys::Escape, On },
		{ T, C->RTSClearSelection, EKeys::BackSpace, On },
		// The RTS layer's polled keys: pan (WASD / arrows) and rotate (E +, Q -)
		{ T, C->RTSPan, EKeys::W, Up }, { T, C->RTSPan, EKeys::Up, Up }, { T, C->RTSPan, EKeys::S, Down }, { T, C->RTSPan, EKeys::Down, Down },
		{ T, C->RTSPan, EKeys::D, R }, { T, C->RTSPan, EKeys::Right, R }, { T, C->RTSPan, EKeys::A, L }, { T, C->RTSPan, EKeys::Left, L },
		{ T, C->RTSRotate, EKeys::E, On }, { T, C->RTSRotate, EKeys::Q, L },
		// Added after the port (not legacy): 3.2 building placement
		{ T, C->RTSBuild, EKeys::B, On },
		// Population growth: call residents out of a house
		{ T, C->RTSCallOut, EKeys::C, On },
		// Building upgrades
		{ T, C->RTSUpgrade, EKeys::U, On },
		// Boats
		{ T, C->RTSVehicle, EKeys::V, On },
		// Selects the Shaman
		{ T, C->RTSSelectShaman, EKeys::SpaceBar, On },
	};

	TMap<const UInputMappingContext*, int32> PerContext;
	for (const FLegacyBinding& B : Legacy)
	{
		PerContext.FindOrAdd(B.Context)++;
		const FEnhancedActionKeyMapping* Found = B.Context->GetMappings().FindByPredicate(
			[&B](const FEnhancedActionKeyMapping& M) { return M.Action == B.Action && M.Key == B.Key; });
		const FString What = FString::Printf(TEXT("%s: %s -> %s"), *B.Context->GetName(), *B.Key.ToString(), *B.Action->GetName());
		if (!TestNotNull(*FString::Printf(TEXT("Mapped (%s)"), *What), Found)) continue;
		const FVector V = Evaluate(*Found, B.Action->ValueType).Get<FVector>();
		TestTrue(*FString::Printf(TEXT("Same value as legacy (%s): got %s"), *What, *V.ToString()), V.Equals(B.Expected, 1e-4));
	}
	TestEqual(TEXT("No extra global mappings"), G->GetMappings().Num(), PerContext.FindRef(G));
	TestEqual(TEXT("No extra Shaman mappings"), S->GetMappings().Num(), PerContext.FindRef(S));
	TestEqual(TEXT("No extra RTS mappings"), T->GetMappings().Num(), PerContext.FindRef(T));

	// A key is never mapped to two actions in one context (Q/E/F/LMB/RMB/wheel differ per mode, never within one).
	for (const UInputMappingContext* Ctx : { G, S, T })
	{
		TMap<FKey, const UInputAction*> Owner;
		for (const FEnhancedActionKeyMapping& M : Ctx->GetMappings())
		{
			const UInputAction*& Prev = Owner.FindOrAdd(M.Key, M.Action);
			TestTrue(*FString::Printf(TEXT("%s: %s has one action"), *Ctx->GetName(), *M.Key.ToString()), Prev == M.Action);
		}
	}
	return true;
}

SHAMAN_INPUT_TEST(FShamanInputModeContextsTest, "Shaman.Input.ModeContexts")
bool FShamanInputModeContextsTest::RunTest(const FString& Parameters)
{
	const UShamanInputConfig* C = UShamanInputConfig::Get();
	TArray<const UInputMappingContext*> Rts, Sham;
	C->GetContextsForMode(EShamanControlMode::RTS, Rts);
	C->GetContextsForMode(EShamanControlMode::Shaman, Sham);
	TestTrue(TEXT("RTS: IMC_RTS + IMC_Global, no IMC_Shaman"),
		Rts.Num() == 2 && Rts.Contains(C->RTSContext.Get()) && Rts.Contains(C->GlobalContext.Get()) && !Rts.Contains(C->ShamanContext.Get()));
	TestTrue(TEXT("Shaman: IMC_Shaman + IMC_Global, no IMC_RTS"),
		Sham.Num() == 2 && Sham.Contains(C->ShamanContext.Get()) && Sham.Contains(C->GlobalContext.Get()) && !Sham.Contains(C->RTSContext.Get()));

	FTribeTestWorld W;
	AShamanCharacter* Shaman = W.SpawnUnit<AShamanCharacter>(W.Data->ShamanUnitId, 0, FVector(0.f, 0.f, 100.f));
	AShamanPlayerController* PC = W.World->SpawnActor<AShamanPlayerController>();
	if (!TestNotNull(TEXT("Shaman"), Shaman) || !TestNotNull(TEXT("Controller"), PC)) return false;
	PC->CameraSettings.ModeBlendTime = 0.f;
	PC->Possess(Shaman);
	TestTrue(TEXT("Start in RTS: RTS contexts active"), PC->GetActiveInputContexts() == Rts);
	PC->ToggleControlMode();
	TestTrue(TEXT("Enter: Shaman contexts active"), PC->GetControlMode() == EShamanControlMode::Shaman && PC->GetActiveInputContexts() == Sham);
	PC->ToggleControlMode();
	TestTrue(TEXT("Enter again: RTS contexts active"), PC->GetControlMode() == EShamanControlMode::RTS && PC->GetActiveInputContexts() == Rts);
	PC->UnPossess();
	PC->Destroy();
	return true;
}

SHAMAN_INPUT_TEST(FShamanInputBindingsTest, "Shaman.Input.Bindings")
bool FShamanInputBindingsTest::RunTest(const FString& Parameters)
{
	const UShamanInputConfig* C = UShamanInputConfig::Get();
	FTribeTestWorld W;
	AShamanCharacter* Shaman = W.SpawnUnit<AShamanCharacter>(W.Data->ShamanUnitId, 0, FVector(0.f, 0.f, 100.f));
	AShamanPlayerController* PC = W.World->SpawnActor<AShamanPlayerController>();
	if (!TestNotNull(TEXT("Shaman"), Shaman) || !TestNotNull(TEXT("Controller"), PC)) return false;

	// ---- Shaman ----
	UEnhancedInputComponent* SI = NewObject<UEnhancedInputComponent>(Shaman);
	Shaman->BindShamanInput(SI);
	TestTrue(TEXT("Move"), HasBinding(SI, C->Move, ETriggerEvent::Triggered));
	TestTrue(TEXT("Look"), HasBinding(SI, C->Look, ETriggerEvent::Triggered));
	TestTrue(TEXT("LookRate"), HasBinding(SI, C->LookRate, ETriggerEvent::Triggered));
	TestTrue(TEXT("Jump press + release"), HasBinding(SI, C->Jump, ETriggerEvent::Started) && HasBinding(SI, C->Jump, ETriggerEvent::Completed));
	for (const UInputAction* A : { C->CastSpell.Get(), C->Melee.Get(), C->Interact.Get(), C->NextSpell.Get(), C->PrevSpell.Get(), C->RallyFollowers.Get() })
		TestTrue(*FString::Printf(TEXT("%s on press"), *A->GetName()), HasBinding(SI, A, ETriggerEvent::Started));
	TestFalse(TEXT("The Shaman binds no RTS or global action"),
		HasBinding(SI, C->RTSSelect, ETriggerEvent::Started) || HasBinding(SI, C->ToggleMode, ETriggerEvent::Started) || HasBinding(SI, C->ToggleDebug, ETriggerEvent::Started));

	// Executing NextSpell / PrevSpell reaches the spell-cycling handlers.
	if (Shaman->Spells->KnownSpellIds.Num() < 2) Shaman->Spells->LearnSpell(TEXT("Convert"));
	if (Shaman->Spells->KnownSpellIds.Num() >= 2)
	{
		const int32 Before = Shaman->GetSelectedSpellIndex();
		TestEqual(TEXT("One NextSpell binding"), Execute(SI, C->NextSpell, ETriggerEvent::Started), 1);
		TestTrue(TEXT("NextSpell selects another spell"), Shaman->GetSelectedSpellIndex() != Before);
		Execute(SI, C->PrevSpell, ETriggerEvent::Started);
		TestEqual(TEXT("PrevSpell goes back"), Shaman->GetSelectedSpellIndex(), Before);
	}
	else AddWarning(TEXT("Fewer than 2 known spells: spell cycling not exercised"));

	// ---- Controller ----
	PC->CameraSettings.ModeBlendTime = 0.f;
	PC->Possess(Shaman);
	UEnhancedInputComponent* CI = NewObject<UEnhancedInputComponent>(PC);
	PC->BindControllerInput(CI);
	for (const UInputAction* A : { C->ToggleMode.Get(), C->ToggleDebug.Get(), C->RTSSelect.Get(), C->RTSCommand.Get(), C->RTSGuardShaman.Get(),
		C->RTSPlaceFlag.Get(), C->RTSRemoveFlag.Get(), C->RTSBuild.Get(), C->RTSUpgrade.Get(), C->RTSVehicle.Get(), C->RTSCallOut.Get(), C->RTSOrbit.Get(), C->RTSZoomIn.Get(), C->RTSZoomOut.Get(),
		C->RTSFocusSelection.Get(), C->RTSFocusShaman.Get(), C->RTSSelectShaman.Get(), C->RTSClearSelection.Get() })
		TestTrue(*FString::Printf(TEXT("%s on press"), *A->GetName()), HasBinding(CI, A, ETriggerEvent::Started));
	TestTrue(TEXT("Select release"), HasBinding(CI, C->RTSSelect, ETriggerEvent::Completed));
	TestTrue(TEXT("Orbit release"), HasBinding(CI, C->RTSOrbit, ETriggerEvent::Completed));
	auto HasValue = [CI](const UInputAction* A) { return CI->GetActionValueBindings().ContainsByPredicate([A](const FEnhancedInputActionValueBinding& B) { return B.GetAction() == A; }); };
	TestTrue(TEXT("Pan and rotate are read as values"), HasValue(C->RTSPan) && HasValue(C->RTSRotate));

	TestTrue(TEXT("Starts in RTS"), PC->GetControlMode() == EShamanControlMode::RTS);
	TestEqual(TEXT("One ToggleMode binding"), Execute(CI, C->ToggleMode, ETriggerEvent::Started), 1);
	TestTrue(TEXT("ToggleMode -> Shaman mode"), PC->GetControlMode() == EShamanControlMode::Shaman);
	Execute(CI, C->ToggleMode, ETriggerEvent::Started);
	TestTrue(TEXT("ToggleMode -> RTS mode"), PC->GetControlMode() == EShamanControlMode::RTS);

	PC->UnPossess();
	PC->Destroy();
	return true;
}
