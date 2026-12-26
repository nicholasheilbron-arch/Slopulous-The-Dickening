#include "Core/ShamanVisuals.h"
#include "Game/ShamanGameData.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "HAL/IConsoleManager.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Sound/SoundBase.h"
#include "Kismet/GameplayStatics.h"
#include "Engine/World.h"

static TAutoConsoleVariable<int32> CVarShamanTeamColors(
	TEXT("shaman.TeamColors"), 1,
	TEXT("1 = testing colours: player tribe blue, other tribes red, Wildmen grey. 0 = tribe colours from game data. ")
	TEXT("Use the ShamanTeamColors command to change it in play (recolours existing units)."),
	ECVF_Default);

bool ShamanVisuals::TeamColorsEnabled() { return CVarShamanTeamColors.GetValueOnGameThread() != 0; }

void ShamanVisuals::SetTeamColorsEnabled(bool bEnabled)
{
	CVarShamanTeamColors.AsVariable()->Set(bEnabled ? 1 : 0, ECVF_SetByConsole);
}

FLinearColor ShamanVisuals::GetTeamColor(int32 TribeId, int32 PlayerTribeId)
{
	if (TribeId < 0) return FLinearColor(0.5f, 0.5f, 0.5f, 1.f);         // Wildmen / unaligned: grey
	if (TribeId == PlayerTribeId) return FLinearColor(0.1f, 0.3f, 1.f, 1.f); // friendly: blue
	return FLinearColor(0.95f, 0.08f, 0.06f, 1.f);                           // enemy: red
}

FLinearColor ShamanVisuals::GetTeamColor(const UObject* WorldContext, int32 TribeId, int32 PlayerTribeId)
{
	const UShamanGameData* Data = UShamanGameData::Get(WorldContext);
	const FTribeDefinition* T = TribeId != PlayerTribeId && Data->Tribes.Num() > 2 ? Data->GetTribe(TribeId) : nullptr;
	return T ? T->Color : GetTeamColor(TribeId, PlayerTribeId);
}

void ShamanVisuals::ApplyMesh(UStaticMeshComponent* Comp, const TSoftObjectPtr<UStaticMesh>& Mesh, UStaticMesh* Fallback,
	const FVector& Scale, const FLinearColor& Tint)
{
	if (!Comp) return;
	UStaticMesh* SM = Mesh.IsNull() ? nullptr : Mesh.LoadSynchronous();
	if (!SM) SM = Fallback;
	if (!SM) return;
	Comp->SetStaticMesh(SM);
	Comp->SetRelativeScale3D(Scale);
	const FBoxSphereBounds B = SM->GetBounds();
	const float BottomZ = (B.Origin.Z - B.BoxExtent.Z) * Scale.Z;
	Comp->SetRelativeLocation(FVector(0.f, 0.f, -BottomZ));
	SetTint(Comp, Tint);
}

void ShamanVisuals::SetTint(UStaticMeshComponent* Comp, const FLinearColor& Tint)
{
	if (!Comp || Comp->GetNumMaterials() == 0) return;
	// UE 5.9's basic shapes come with a material that has no colour to set: give those the one that has.
	UMaterialInterface* Base = Comp->GetMaterial(0);
	FLinearColor Unused;
	if (!Base || (Base->GetPathName().StartsWith(TEXT("/Engine/")) && !Base->GetVectorParameterValue(FMaterialParameterInfo(TEXT("Color")), Unused)))
		Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	if (UMaterialInstanceDynamic* MID = Comp->CreateDynamicMaterialInstance(0, Base))
		MID->SetVectorParameterValue(TEXT("Color"), Tint);
}

static UMaterialInterface* LoadOr(const TCHAR* Path)
{
	UMaterialInterface* M = LoadObject<UMaterialInterface>(nullptr, Path, nullptr, LOAD_NoWarn | LOAD_Quiet);
	return M ? M : ShamanVisuals::GetVertexColorMaterial();
}

UMaterialInterface* ShamanVisuals::GetTerrainMaterial() { return LoadOr(TEXT("/Game/Materials/M_Terrain.M_Terrain")); }
UMaterialInterface* ShamanVisuals::GetLavaMaterial() { return LoadOr(TEXT("/Game/Materials/M_Lava.M_Lava")); }
UMaterialInterface* ShamanVisuals::GetFootprintMaterial() { return LoadOr(TEXT("/Game/Materials/M_Footprint.M_Footprint")); }
UMaterialInterface* ShamanVisuals::GetGlowMaterial() { return LoadOr(TEXT("/Game/Materials/M_Glow.M_Glow")); }

UMaterialInterface* ShamanVisuals::GetVertexColorMaterial()
{
	return LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/EngineDebugMaterials/VertexColorMaterial.VertexColorMaterial"));
}

UNiagaraComponent* ShamanVisuals::SpawnFX(const UObject* WorldContext, const TSoftObjectPtr<UNiagaraSystem>& FX, const FVector& Location)
{
	if (FX.IsNull() || !WorldContext || !WorldContext->GetWorld()) return nullptr;
	UNiagaraSystem* System = FX.LoadSynchronous();
	return System ? UNiagaraFunctionLibrary::SpawnSystemAtLocation(WorldContext, System, Location) : nullptr;
}

void ShamanVisuals::PlaySound(const UObject* WorldContext, const TSoftObjectPtr<USoundBase>& Sound, const FVector& Location)
{
	if (Sound.IsNull() || !WorldContext || !WorldContext->GetWorld()) return;
	if (USoundBase* S = Sound.LoadSynchronous()) UGameplayStatics::PlaySoundAtLocation(WorldContext, S, Location);
}
