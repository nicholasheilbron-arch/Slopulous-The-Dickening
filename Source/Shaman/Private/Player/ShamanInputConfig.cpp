#include "Player/ShamanInputConfig.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "InputModifiers.h"
#include "InputCoreTypes.h"
#include "UObject/Package.h"

namespace
{
	UInputAction* MakeAction(UObject* Outer, const TCHAR* Name, EInputActionValueType Type = EInputActionValueType::Boolean)
	{
		UInputAction* A = NewObject<UInputAction>(Outer, Name);
		A->ValueType = Type;
		return A;
	}

	/** Maps Key to Action. bToY moves a 1D key value onto Y (Axis2D actions); bNegate flips the sign. */
	void Map(UInputMappingContext* Ctx, const UInputAction* Action, const FKey& Key, bool bToY = false, bool bNegate = false)
	{
		FEnhancedActionKeyMapping& M = Ctx->MapKey(Action, Key);
		if (bToY)
		{
			UInputModifierSwizzleAxis* S = NewObject<UInputModifierSwizzleAxis>(Ctx);
			S->Order = EInputAxisSwizzle::YXZ;
			M.Modifiers.Add(S);
		}
		if (bNegate) M.Modifiers.Add(NewObject<UInputModifierNegate>(Ctx));
	}
}

const UShamanInputConfig* UShamanInputConfig::Get()
{
	// Rooted for the life of the process (never released: the engine tears the object system down at exit).
	static UShamanInputConfig* Config = nullptr;
	if (!Config)
	{
		Config = NewObject<UShamanInputConfig>(GetTransientPackage(), TEXT("ShamanInputConfig"));
		Config->AddToRoot();
		Config->Build();
	}
	return Config;
}

void UShamanInputConfig::GetContextsForMode(EShamanControlMode Mode, TArray<const UInputMappingContext*>& Out) const
{
	Out.Reset();
	Out.Add(Mode == EShamanControlMode::RTS ? RTSContext.Get() : ShamanContext.Get());
	Out.Add(GlobalContext.Get());
}

TArray<const UInputAction*> UShamanInputConfig::GetAllActions() const
{
	return { ToggleMode, ToggleDebug,
		Move, Look, LookRate, Jump, CastSpell, Melee, Interact, NextSpell, PrevSpell, RallyFollowers,
		RTSSelect, RTSCommand, RTSGuardShaman, RTSPlaceFlag, RTSRemoveFlag, RTSBuild, RTSUpgrade, RTSVehicle, RTSCallOut, RTSOrbit, RTSZoomIn, RTSZoomOut,
		RTSFocusSelection, RTSFocusShaman, RTSSelectShaman, RTSClearSelection, RTSPan, RTSRotate };
}

void UShamanInputConfig::Build()
{
	using T = EInputActionValueType;

	GlobalContext = NewObject<UInputMappingContext>(this, TEXT("IMC_Global"));
	ShamanContext = NewObject<UInputMappingContext>(this, TEXT("IMC_Shaman"));
	RTSContext = NewObject<UInputMappingContext>(this, TEXT("IMC_RTS"));

	// ---- Global ----
	ToggleMode = MakeAction(this, TEXT("IA_ToggleMode"));
	ToggleDebug = MakeAction(this, TEXT("IA_ToggleDebug"));
	Map(GlobalContext, ToggleMode, EKeys::Enter);
	Map(GlobalContext, ToggleDebug, EKeys::F3);

	// ---- Shaman mode (the UE4 DefaultInput.ini mappings, 1:1) ----
	Move = MakeAction(this, TEXT("IA_Move"), T::Axis2D);
	Map(ShamanContext, Move, EKeys::W, /*Y*/ true);
	Map(ShamanContext, Move, EKeys::S, true, /*neg*/ true);
	Map(ShamanContext, Move, EKeys::Gamepad_LeftY, true);
	Map(ShamanContext, Move, EKeys::D);
	Map(ShamanContext, Move, EKeys::A, false, true);
	Map(ShamanContext, Move, EKeys::Gamepad_LeftX);

	Look = MakeAction(this, TEXT("IA_Look"), T::Axis2D);
	Map(ShamanContext, Look, EKeys::MouseX);
	Map(ShamanContext, Look, EKeys::MouseY, true, true);          // legacy LookUp scale -1

	LookRate = MakeAction(this, TEXT("IA_LookRate"), T::Axis2D);
	Map(ShamanContext, LookRate, EKeys::Gamepad_RightX);
	Map(ShamanContext, LookRate, EKeys::Gamepad_RightY, true, true); // legacy LookUpRate scale -1

	Jump = MakeAction(this, TEXT("IA_Jump"));
	Map(ShamanContext, Jump, EKeys::SpaceBar);
	Map(ShamanContext, Jump, EKeys::Gamepad_FaceButton_Bottom);

	CastSpell = MakeAction(this, TEXT("IA_CastSpell"));
	Map(ShamanContext, CastSpell, EKeys::LeftMouseButton);
	Map(ShamanContext, CastSpell, EKeys::Gamepad_RightTrigger);

	Melee = MakeAction(this, TEXT("IA_Melee"));
	Map(ShamanContext, Melee, EKeys::RightMouseButton);
	Map(ShamanContext, Melee, EKeys::F);
	Map(ShamanContext, Melee, EKeys::Gamepad_FaceButton_Left);

	Interact = MakeAction(this, TEXT("IA_Interact"));
	Map(ShamanContext, Interact, EKeys::E);
	Map(ShamanContext, Interact, EKeys::Gamepad_FaceButton_Right);

	NextSpell = MakeAction(this, TEXT("IA_NextSpell"));
	Map(ShamanContext, NextSpell, EKeys::MouseScrollUp);
	Map(ShamanContext, NextSpell, EKeys::Q);
	Map(ShamanContext, NextSpell, EKeys::Gamepad_RightShoulder);

	PrevSpell = MakeAction(this, TEXT("IA_PrevSpell"));
	Map(ShamanContext, PrevSpell, EKeys::MouseScrollDown);
	Map(ShamanContext, PrevSpell, EKeys::Gamepad_LeftShoulder);

	RallyFollowers = MakeAction(this, TEXT("IA_RallyFollowers"));
	Map(ShamanContext, RallyFollowers, EKeys::R);
	Map(ShamanContext, RallyFollowers, EKeys::Gamepad_FaceButton_Top);

	// ---- RTS mode (the UE4 RTS input layer, 1:1) ----
	RTSSelect = MakeAction(this, TEXT("IA_RTS_Select"));
	Map(RTSContext, RTSSelect, EKeys::LeftMouseButton);
	RTSCommand = MakeAction(this, TEXT("IA_RTS_Command"));
	Map(RTSContext, RTSCommand, EKeys::RightMouseButton);
	RTSGuardShaman = MakeAction(this, TEXT("IA_RTS_GuardShaman"));
	Map(RTSContext, RTSGuardShaman, EKeys::G);
	RTSPlaceFlag = MakeAction(this, TEXT("IA_RTS_PlaceFlag"));
	Map(RTSContext, RTSPlaceFlag, EKeys::P);
	RTSRemoveFlag = MakeAction(this, TEXT("IA_RTS_RemoveFlag"));
	Map(RTSContext, RTSRemoveFlag, EKeys::Delete);
	RTSBuild = MakeAction(this, TEXT("IA_RTS_Build"));
	Map(RTSContext, RTSBuild, EKeys::B); // 3.2: not a legacy binding
	RTSUpgrade = MakeAction(this, TEXT("IA_RTS_Upgrade"));
	Map(RTSContext, RTSUpgrade, EKeys::U); // not a legacy binding
	RTSVehicle = MakeAction(this, TEXT("IA_RTS_Vehicle"));
	Map(RTSContext, RTSVehicle, EKeys::V); // not a legacy binding
	RTSCallOut = MakeAction(this, TEXT("IA_RTS_CallOut"));
	Map(RTSContext, RTSCallOut, EKeys::C); // population: not a legacy binding
	RTSOrbit = MakeAction(this, TEXT("IA_RTS_Orbit"));
	Map(RTSContext, RTSOrbit, EKeys::MiddleMouseButton);
	RTSZoomIn = MakeAction(this, TEXT("IA_RTS_ZoomIn"));
	Map(RTSContext, RTSZoomIn, EKeys::MouseScrollUp);
	RTSZoomOut = MakeAction(this, TEXT("IA_RTS_ZoomOut"));
	Map(RTSContext, RTSZoomOut, EKeys::MouseScrollDown);
	RTSFocusSelection = MakeAction(this, TEXT("IA_RTS_FocusSelection"));
	Map(RTSContext, RTSFocusSelection, EKeys::F);
	RTSFocusShaman = MakeAction(this, TEXT("IA_RTS_FocusShaman"));
	Map(RTSContext, RTSFocusShaman, EKeys::Home);
	RTSSelectShaman = MakeAction(this, TEXT("IA_RTS_SelectShaman"));
	Map(RTSContext, RTSSelectShaman, EKeys::SpaceBar); // not a legacy binding
	RTSClearSelection = MakeAction(this, TEXT("IA_RTS_ClearSelection"));
	Map(RTSContext, RTSClearSelection, EKeys::Escape);
	Map(RTSContext, RTSClearSelection, EKeys::BackSpace);

	RTSPan = MakeAction(this, TEXT("IA_RTS_Pan"), T::Axis2D);
	Map(RTSContext, RTSPan, EKeys::W, true);
	Map(RTSContext, RTSPan, EKeys::Up, true);
	Map(RTSContext, RTSPan, EKeys::S, true, true);
	Map(RTSContext, RTSPan, EKeys::Down, true, true);
	Map(RTSContext, RTSPan, EKeys::D);
	Map(RTSContext, RTSPan, EKeys::Right);
	Map(RTSContext, RTSPan, EKeys::A, false, true);
	Map(RTSContext, RTSPan, EKeys::Left, false, true);

	RTSRotate = MakeAction(this, TEXT("IA_RTS_Rotate"), T::Axis1D);
	Map(RTSContext, RTSRotate, EKeys::E);
	Map(RTSContext, RTSRotate, EKeys::Q, false, true);
}
