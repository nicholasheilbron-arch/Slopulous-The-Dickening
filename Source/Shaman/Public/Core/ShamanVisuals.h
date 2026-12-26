#pragma once
#include "CoreMinimal.h"

class UStaticMesh;
class UStaticMeshComponent;
class UMaterialInterface;
class UNiagaraSystem;
class UNiagaraComponent;
class USoundBase;

/** Helpers for data-driven placeholder art (engine basic shapes tinted through BasicShapeMaterial's "Color"). */
namespace ShamanVisuals
{
	/** Assigns Mesh (or Fallback when the soft pointer is empty), scale and tint, and lifts the component so the
	 *  mesh's bottom sits on the actor origin. */
	SHAMAN_API void ApplyMesh(UStaticMeshComponent* Comp, const TSoftObjectPtr<UStaticMesh>& Mesh, UStaticMesh* Fallback,
		const FVector& Scale, const FLinearColor& Tint);
	SHAMAN_API void SetTint(UStaticMeshComponent* Comp, const FLinearColor& Tint);
	/** The planet's ground: vertex colours, with fine contour lines and a little grain (Tools/make_materials.py). */
	SHAMAN_API UMaterialInterface* GetTerrainMaterial();
	/** Glowing, flowing lava coloured by the vertices (Tools/make_materials.py). */
	SHAMAN_API UMaterialInterface* GetLavaMaterial();
	/** See-through glow in the vertices' colour and alpha: a planned building's footprint (Tools/make_materials.py). */
	SHAMAN_API UMaterialInterface* GetFootprintMaterial();
	/** Bright light in the vertices' colour, as strong as their alpha: magic (Tools/make_materials.py). */
	SHAMAN_API UMaterialInterface* GetGlowMaterial();
	/** Stand-in material for generated ground and sea: lit, coloured by the vertices. */
	SHAMAN_API UMaterialInterface* GetVertexColorMaterial();

	/** The one place gameplay spawns one-shot VFX (F4): a Niagara system at Location, loaded from its soft pointer.
	 *  Empty pointer, failed load or no world: nothing spawns, returns null. Spells never call FX APIs directly. */
	SHAMAN_API UNiagaraComponent* SpawnFX(const UObject* WorldContext, const TSoftObjectPtr<UNiagaraSystem>& FX, const FVector& Location);
	/** One-shot sound at Location (same rules as SpawnFX). */
	SHAMAN_API void PlaySound(const UObject* WorldContext, const TSoftObjectPtr<USoundBase>& Sound, const FVector& Location);

	/** Testing aid (console: ShamanTeamColors 0/1, cvar shaman.TeamColors, default on). When on, units are tinted by
	 *  relation to the player instead of by their tribe's data colour: player tribe blue, any other tribe red,
	 *  Wildmen (no tribe) grey. Visual only; no gameplay reads this. */
	SHAMAN_API bool TeamColorsEnabled();
	SHAMAN_API void SetTeamColorsEnabled(bool bEnabled);
	SHAMAN_API FLinearColor GetTeamColor(int32 TribeId, int32 PlayerTribeId);
	/** The same, but with several enemy tribes in the game each has its own colour (FTribeDefinition::Color). */
	SHAMAN_API FLinearColor GetTeamColor(const UObject* WorldContext, int32 TribeId, int32 PlayerTribeId);
}
