#include "World/ShamanCircleFlash.h"
#include "Buildings/BuildingActor.h"
#include "Characters/ShamanStatusComponent.h"
#include "Characters/ShamanUnitBase.h"
#include "Components/PointLightComponent.h"
#include "Core/ShamanLog.h"
#include "Core/ShamanVisuals.h"
#include "Game/ShamanGameData.h"
#include "EngineUtils.h"
#include "ProceduralMeshComponent.h"
#include "Spells/ShamanSpellActor.h"
#include "Terrain/ShamanSpace.h"
#include "TribeComponent.h"
#include "TribeMemberComponent.h"
#include "TribeRegistrySubsystem.h"
#include "Tribes/TribeSubsystem.h"
#include "World/ShamanGround.h"

namespace
{
	constexpr float PulseSeconds = 1.3f, LookSeconds = 2.4f;
	constexpr int32 RingPoints = 72, NumSparkles = 90, NumBeams = 3;
}

AShamanCircleFlash::AShamanCircleFlash()
{
	PrimaryActorTick.bCanEverTick = true;
	Glow = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("Glow"));
	Glow->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Glow->SetCastShadow(false);
	RootComponent = Glow;
	Light = CreateDefaultSubobject<UPointLightComponent>(TEXT("Light"));
	Light->SetupAttachment(Glow);
	Light->SetRelativeLocation(FVector(0.f, 0.f, 350.f));
	Light->SetCastShadows(false);
	Light->SetLightColor(FLinearColor(0.75f, 0.88f, 1.f));
	Light->SetIntensity(0.f);
	SetCanBeDamaged(false);
}

float AShamanCircleFlash::GetReach(const ABuildingActor* Circle)
{
	return Circle ? Circle->GetFootprintRadius() + UShamanGameData::Get(Circle)->Reincarnation.FlashReach : 0.f;
}

int32 AShamanCircleFlash::LevelGround(ABuildingActor* Circle)
{
	const FShamanGround Ground(Circle);
	if (!Ground.IsEditable()) return 0;
	const FReincarnationConfig& C = UShamanGameData::Get(Circle)->Reincarnation;
	const FVector Middle = Circle->GetActorLocation();
	const float Level = FMath::Max(Ground.HeightAt(Middle), C.MinHeightOverSea);
	const float Flat = Circle->GetFootprintRadius() + C.LevelMargin;
	const float Rise = FMath::Tan(FMath::DegreesToRadians(UShamanGameData::Get(Circle)->Construction.BankSlopeDegrees));
	// Level out to the margin, then banks she can walk, up or down to the land as it is; they end where they meet it.
	float Outer = Flat;
	for (float R = 0.f; R <= Flat + C.MaxBank; R += 100.f)
		for (int32 i = 0; i < 24; ++i)
		{
			const FVector2D P = FVector2D(FMath::Cos(i * PI / 12.f), FMath::Sin(i * PI / 12.f)) * R;
			if (FMath::Abs(Ground.HeightAt(FShamanSpace::OffsetAlongGround(Circle, Middle, P)) - Level) > FMath::Max(0.f, R - Flat) * Rise) Outer = FMath::Max(Outer, R + 200.f);
		}
	return Ground.Edit(Middle, FMath::Min(Outer, Flat + C.MaxBank), [&](int32, const FVector2D& P, float H) -> float
	{
		const float Bank = FMath::Max(0.f, (float)P.Size() - Flat) * Rise;
		return FMath::Clamp(H, Level - Bank, Level + Bank);
	}, true, 0.f, Circle);
}

AShamanCircleFlash* AShamanCircleFlash::Fire(ABuildingActor* Circle, float LookDelay, FCircleFlashResult* OutResult)
{
	if (!IsValid(Circle) || !Circle->GetWorld()) return nullptr;
	UWorld* World = Circle->GetWorld();
	const FReincarnationConfig& C = UShamanGameData::Get(Circle)->Reincarnation;
	const float Reach = GetReach(Circle);
	FCircleFlashResult Result;
	Result.GroundPoints = LevelGround(Circle);
	const FVector Middle = Circle->GetActorLocation(); // the circle rode along with its ground

	for (TActorIterator<AShamanSpellActor> It(World); It; ++It)
		if (It->PutOutLava(Middle, Reach)) ++Result.LavaPutOut;

	const UTribeSubsystem* Tribes = World->GetSubsystem<UTribeSubsystem>();
	UTribeComponent* Tribe = Tribes ? Tribes->GetTribeComponent(Circle->TribeId) : nullptr;
	if (const UTribeRegistrySubsystem* Registry = UTribeRegistrySubsystem::Get(Circle))
	{
		TArray<UTribeMemberComponent*> Near;
		Registry->GetMembersInRadius(Middle, Reach + 500.f, Near); // straight-line distance: some may stand high or low
		TArray<TWeakObjectPtr<UTribeMemberComponent>> Members(Near); // converting may replace actors
		for (const TWeakObjectPtr<UTribeMemberComponent>& W : Members)
		{
			UTribeMemberComponent* M = W.Get();
			AShamanUnitBase* U = M ? Cast<AShamanUnitBase>(M->GetOwner()) : nullptr;
			if (!U || !U->IsAlive() || U->IsShaman() || U->IsInsideBuilding() || U->GetTribeId() == Circle->TribeId) continue;
			if (FShamanSpace::HorizontalDistance(Circle, Middle, U->GetActorLocation()) > Reach) continue;
			if (U->GetTribeId() < 0)
			{
				if (!Tribe || !M->CanBeConvertedTo(Circle->TribeId, EConversionKind::Recruit)) continue;
				if (!Tribe->CanAddFollowers(M->PopulationCost)) { ++Result.NoRoom; continue; }
				if (M->ConvertToTribe(Tribe, EConversionKind::Recruit)) ++Result.Converted;
				continue;
			}
			const EUnitRole Kind = U->GetRow().Role;
			const bool bSteady = Kind == EUnitRole::Warrior || Kind == EUnitRole::FireWarrior;
			// The panic every spell uses: it drops its task and runs until it wears off.
			U->SetFleeFrom(Middle, Reach);
			if (U->Status && U->Status->Apply(ShamanStatusTags::Swarming(), bSteady ? C.WarriorFleeSeconds : C.FleeSeconds, Circle->TribeId, 1.f)) ++Result.Fled;
		}
	}
	UE_LOG(LogShaman, Log, TEXT("[Circle] tribe %d's circle flashes: %d ground points levelled, %d enemies flee, %d Wildmen join (%d without room), lava of %d spells put out."),
		Circle->TribeId, Result.GroundPoints, Result.Fled, Result.Converted, Result.NoRoom, Result.LavaPutOut);
	if (OutResult) *OutResult = Result;

	ShamanVisuals::SpawnFX(Circle, C.FlashVFX, Middle);
	ShamanVisuals::PlaySound(Circle, C.FlashSound, Middle);
	FActorSpawnParameters P;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AShamanCircleFlash* Flash = World->SpawnActor<AShamanCircleFlash>(StaticClass(), FTransform(FShamanSpace::UprightRotation(Circle, Middle, FVector(1.f, 0.f, 0.f)), Middle), P);
	if (Flash)
	{
		Flash->Reach = Reach;
		Flash->Age = -LookDelay;
		Flash->Light->SetAttenuationRadius(Reach * 3.f);
		FRandomStream Rng(World->GetTimeSeconds() * 1000.f + Circle->TribeId);
		for (int32 i = 0; i < NumSparkles; ++i)
		{
			FSparkle& One = Flash->Sparkles.AddDefaulted_GetRef();
			One.Angle = Rng.FRand() * 2.f * PI;
			One.Lag = (float)Rng.FRandRange(0.35f, 1.05f);
			One.Rise = (float)Rng.FRandRange(60.f, 420.f);
			One.Size = (float)Rng.FRandRange(16.f, 42.f);
			One.Phase = Rng.FRand() * 6.f;
		}
	}
	return Flash;
}

void AShamanCircleFlash::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Age += FMath::Min(DeltaSeconds, 0.05f); // a slow frame (the first ones of a game) doesn't skip it
	if (Age >= LookSeconds) { Destroy(); return; }
	if (Age >= 0.f) Draw();
}

void AShamanCircleFlash::Draw()
{
	const FShamanGround Ground(this);
	const FTransform Xf = GetActorTransform();
	const FVector Middle = GetActorLocation(), Up = FShamanSpace::GetUp(this, Middle);
	const float Flash = FMath::Exp(-3.2f * Age) * FMath::Clamp(Age / 0.06f, 0.f, 1.f);
	Light->SetIntensity(Flash * 9000.f);

	TArray<FVector> Verts, Normals;
	TArray<FLinearColor> Colors;
	TArray<int32> Tris;
	auto Vert = [&](const FVector& World, const FLinearColor& Color, float Alpha)
	{
		Normals.Add(FVector::UpVector);
		Colors.Add(FLinearColor(Color.R, Color.G, Color.B, FMath::Clamp(Alpha, 0.f, 1.f)));
		return Verts.Add(Xf.InverseTransformPosition(World));
	};
	auto Quad = [&](int32 A, int32 B, int32 C, int32 D) { Tris.Append({ A, B, C, A, C, D }); };
	auto OnGround = [&](const FVector2D& Offset, float Over)
	{
		const FVector P = FShamanSpace::OffsetAlongGround(this, Middle, Offset);
		return (Ground.IsEditable() ? Ground.PointAt(P) : P) + Up * Over;
	};

	// The pulse: a bright ring on the ground, running out to the edge of what the flash reaches, over a fading glow.
	const float Run = FMath::Clamp(Age / PulseSeconds, 0.f, 1.f), Front = Reach * FMath::InterpEaseOut(0.f, 1.f, Run, 1.6f);
	const float Fade = FMath::Clamp((LookSeconds - Age) / (LookSeconds - PulseSeconds), 0.f, 1.f);
	const float Radii[] = { 0.f, FMath::Max(0.f, Front - 140.f), FMath::Max(0.f, Front - 25.f), Front, Front + 20.f };
	const float Alphas[] = { Flash, 0.12f + 0.6f * Flash, 0.75f, 0.7f, 0.f };
	const FLinearColor Pale(0.55f, 0.8f, 1.f), White(1.f, 1.f, 1.f), Gold(1.f, 0.85f, 0.45f);
	const int32 Rings = UE_ARRAY_COUNT(Radii);
	for (int32 i = 0; i <= RingPoints; ++i)
	{
		const float A = 2.f * PI * i / RingPoints;
		for (int32 k = 0; k < Rings; ++k) Vert(OnGround(FVector2D(FMath::Cos(A), FMath::Sin(A)) * Radii[k], 16.f), k >= 2 ? White : Pale, Alphas[k] * Fade * (Run >= 1.f && k >= 2 ? Fade : 1.f));
	}
	for (int32 i = 0; i < RingPoints; ++i)
		for (int32 k = 0; k < Rings - 1; ++k) Quad(i * Rings + k, i * Rings + k + 1, (i + 1) * Rings + k + 1, (i + 1) * Rings + k);

	// The light that stands over the circle: upright sheets, bright at the foot.
	const FVector Fwd = GetActorForwardVector(), Side = GetActorRightVector();
	for (int32 i = 0; i < NumBeams; ++i)
	{
		const float A = PI * i / NumBeams;
		const FVector Way = Fwd * FMath::Cos(A) + Side * FMath::Sin(A);
		const float Half = Reach * 0.38f, Tall = 1100.f;
		const int32 L = Vert(Middle - Way * Half, Pale, 0.f), M = Vert(Middle, White, Flash), R = Vert(Middle + Way * Half, Pale, 0.f);
		const int32 LT = Vert(Middle - Way * Half + Up * Tall, Pale, 0.f), MT = Vert(Middle + Up * Tall, Pale, 0.f), RT = Vert(Middle + Way * Half + Up * Tall, Pale, 0.f);
		Quad(L, M, MT, LT);
		Quad(M, R, RT, MT);
	}

	// Sparkles: small four-pointed stars that the pulse carries out and leaves rising behind it.
	for (const FSparkle& S : Sparkles)
	{
		const float Out = Front * S.Lag, Twinkle = 0.55f + 0.45f * FMath::Sin(Age * 19.f + S.Phase * 3.f);
		const FVector At = OnGround(FVector2D(FMath::Cos(S.Angle), FMath::Sin(S.Angle)) * Out, 25.f + S.Rise * Age / LookSeconds);
		const FVector Way = Fwd * FMath::Cos(S.Phase) + Side * FMath::Sin(S.Phase);
		const float Big = S.Size * (0.6f + Twinkle), Alpha = Twinkle * Fade * FMath::Clamp(Age / 0.15f, 0.f, 1.f), Thin = 0.16f;
		const FLinearColor& Color = S.Phase < 3.f ? White : Gold;
		const int32 T = Vert(At + Up * Big, Color, Alpha), B = Vert(At - Up * Big, Color, Alpha), L = Vert(At - Way * Big, Color, Alpha), R = Vert(At + Way * Big, Color, Alpha);
		const int32 TL = Vert(At + (Up - Way) * Big * Thin, Color, Alpha), TR = Vert(At + (Up + Way) * Big * Thin, Color, Alpha);
		const int32 BL = Vert(At - (Up + Way) * Big * Thin, Color, Alpha), BR = Vert(At - (Up - Way) * Big * Thin, Color, Alpha);
		Tris.Append({ T, TR, TL, R, BR, TR, B, BL, BR, L, TL, BL });
		Quad(TL, TR, BR, BL);
	}

	if (Glow->GetNumSections() > 0) Glow->UpdateMeshSection_LinearColor(0, Verts, Normals, {}, Colors, {}, false);
	else
	{
		Glow->CreateMeshSection_LinearColor(0, Verts, Tris, Normals, {}, Colors, {}, false, false);
		Glow->SetMaterial(0, ShamanVisuals::GetGlowMaterial());
	}
}
