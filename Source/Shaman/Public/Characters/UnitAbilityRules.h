#pragma once
#include "CoreMinimal.h"
#include "ShamanTypes.h"

/** Pure rules for the trained units' abilities (Slice 3 milestone 3.3). */
struct SHAMAN_API FPreachRules
{
	/**
	 * Can a preacher of PreacherTribe hold a unit as a listener? Only another tribe's followers (not Wildmen), and never
	 * Shamans or preachers. The caller also checks the listener is alive, out in the open and not held by another
	 * preacher.
	 */
	static bool CanPreachTo(int32 PreacherTribe, int32 ListenerTribe, bool bListenerIsFollower, EUnitRole ListenerRole)
	{
		if (PreacherTribe < 0 || ListenerTribe < 0 || ListenerTribe == PreacherTribe || !bListenerIsFollower) return false;
		return ListenerRole != EUnitRole::Shaman && ListenerRole != EUnitRole::Preacher;
	}
	/** A listener stays held until it walks (or is knocked) this far out of the preaching radius. */
	static float KeepRadius(float PreachRadius) { return PreachRadius * 1.25f; }
};
