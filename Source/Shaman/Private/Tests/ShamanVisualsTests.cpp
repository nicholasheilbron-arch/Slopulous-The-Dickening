#include "Misc/AutomationTest.h"
#include "Tests/ShamanTribeTestWorld.h"
#include "Core/ShamanVisuals.h"
#include "NiagaraSystem.h"
#include "Sound/SoundBase.h"

using namespace ShamanTribeTestsPrivate;

/**
 * F4: ShamanVisuals::SpawnFX / PlaySound are the only VFX/SFX entry points for gameplay. They must be safe with the
 * data the game has today (no VFX assigned anywhere): empty pointers, missing assets and no world spawn nothing.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FShamanVisualsSpawnFXTest, "Shaman.Visuals.SpawnFX",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FShamanVisualsSpawnFXTest::RunTest(const FString& Parameters)
{
	FTribeTestWorld W;
	const FVector At(0.f, 0.f, 100.f);
	TestNull(TEXT("Empty VFX: nothing spawns"), ShamanVisuals::SpawnFX(W.World, TSoftObjectPtr<UNiagaraSystem>(), At));
	AddExpectedError(TEXT("NS_DoesNotExist"), EAutomationExpectedErrorFlags::Contains, 0); // the loader may warn; tolerated
	TestNull(TEXT("Missing asset: nothing spawns"),
		ShamanVisuals::SpawnFX(W.World, TSoftObjectPtr<UNiagaraSystem>(FSoftObjectPath(TEXT("/Game/FX/NS_DoesNotExist.NS_DoesNotExist"))), At));
	TestNull(TEXT("No world context: nothing spawns"), ShamanVisuals::SpawnFX(nullptr, TSoftObjectPtr<UNiagaraSystem>(), At));
	ShamanVisuals::PlaySound(W.World, TSoftObjectPtr<USoundBase>(), At); // must not crash
	ShamanVisuals::PlaySound(nullptr, TSoftObjectPtr<USoundBase>(), At);
	return true;
}
