// The round map of the side panel: what is where on it (FShamanMinimap), and how AShamanHUD draws it.
#include "UI/ShamanMinimap.h"
#include "Buildings/BuildingActor.h"
#include "MonumentActor.h"
#include "Vehicles/ShamanVehicle.h"
#include "CanvasItem.h"
#include "Characters/ShamanCharacter.h"
#include "Characters/ShamanUnitBase.h"
#include "Core/ShamanVisuals.h"
#include "Engine/Canvas.h"
#include "Engine/Texture2D.h"
#include "EngineUtils.h"
#include "Player/ShamanPlayerController.h"
#include "Player/ShamanRTSCamera.h"
#include "Terrain/CubeSphereTerrainBackend.h"
#include "Terrain/ShamanSpace.h"
#include "TextureResource.h"
#include "UI/ShamanHUD.h"
#include "World/ShamanGround.h"

FShamanMinimap FShamanMinimap::Make(const UObject* Ctx, const FVector& InMiddle, const FVector& Forward, int32 Zoom)
{
	FShamanMinimap M;
	M.Middle = InMiddle;
	FPlanetFrame F;
	const float Widest = FShamanSpace::GetPlanet(Ctx, F) ? F.Radius * PI * 0.5f : 24000.f; // half the planet
	M.Range = Widest * (Zoom <= 0 ? 0.25f : Zoom == 1 ? 0.5f : 1.f);
	const FVector Up = FShamanSpace::GetUp(Ctx, InMiddle);
	FVector Ahead = FVector::VectorPlaneProject(Forward, Up).GetSafeNormal();
	if (Ahead.IsNearlyZero()) Ahead = FVector::VectorPlaneProject(FVector::ForwardVector, Up).GetSafeNormal();
	const FVector2D T = FShamanSpace::GroundOffset(Ctx, InMiddle, InMiddle + Ahead * 100.f).GetSafeNormal();
	const FVector2D R = FShamanSpace::GroundOffset(Ctx, InMiddle, InMiddle + FVector::CrossProduct(Up, Ahead) * 100.f).GetSafeNormal();
	if (!T.IsNearlyZero() && !R.IsNearlyZero()) { M.Top = T; M.Right = R; }
	return M;
}

bool FShamanMinimap::ToMap(const UObject* Ctx, const FVector& Place, FVector2D& Out) const
{
	if (!IsValid()) return false;
	FPlanetFrame F;
	if (FShamanSpace::GetPlanet(Ctx, F) && FVector::DotProduct(F.GetDirection(Middle), F.GetDirection(Place)) < -0.01f) return false; // the far side
	const FVector2D O = FShamanSpace::GroundOffset(Ctx, Middle, Place) / Range;
	Out = FVector2D(FVector2D::DotProduct(O, Right), -FVector2D::DotProduct(O, Top));
	return Out.SizeSquared() <= 1.f;
}

bool FShamanMinimap::ToMapOrEdge(const UObject* Ctx, const FVector& Place, FVector2D& Out) const
{
	if (ToMap(Ctx, Place, Out)) return true;
	const FVector2D Way = FShamanSpace::GroundOffset(Ctx, Middle, Place).GetSafeNormal();
	Out = FVector2D(FVector2D::DotProduct(Way, Right), -FVector2D::DotProduct(Way, Top));
	if (Out.IsNearlyZero()) Out = FVector2D(0.f, 1.f); // right on the other side: every way is the nearest
	return false;
}

FVector FShamanMinimap::ToWorld(const UObject* Ctx, const FVector2D& Spot) const
{
	return FShamanGround(Ctx).PointAt(FShamanSpace::OffsetAlongGround(Ctx, Middle, (Right * Spot.X - Top * Spot.Y) * Range));
}

bool FShamanMinimap::LooksLike(const UObject* Ctx, const FShamanMinimap& Other) const
{
	return IsValid() && Range == Other.Range && FVector::DistSquared(Middle, Other.Middle) < FMath::Square(Range * 0.004f)
		&& FVector2D::DotProduct(Top, Other.Top) > 0.99998f;
}

void FShamanMinimap::Paint(const UObject* Ctx, int32 Size, TArray<FColor>& Out) const
{
	Out.Init(FColor(0, 0, 0, 0), Size * Size);
	const FShamanGround Ground(Ctx);
	if (!IsValid() || Size < 2 || !Ground.IsEditable()) return;
	FPlanetFrame Frame;
	const bool bPlanet = FShamanSpace::GetPlanet(Ctx, Frame);
	const FShamanSpace::FTangentPlane Plane(Frame, Middle);
	const float Step = 2.f / Size;
	auto SpotOf = [&](int32 I, int32 J) { return FVector2D((I + 0.5f) * Step - 1.f, (J + 0.5f) * Step - 1.f); };
	// One more all round, for the slopes at the edge.
	const int32 N = Size + 2;
	TArray<float> Heights;
	Heights.SetNumUninitialized(N * N);
	for (int32 J = 0; J < N; ++J)
		for (int32 I = 0; I < N; ++I)
		{
			const FVector2D Spot = SpotOf(I - 1, J - 1);
			float& H = Heights[J * N + I];
			H = 0.f;
			if (Spot.SizeSquared() > FMath::Square(1.f + 2.f * Step)) continue;
			const FVector2D Offset = (Right * Spot.X - Top * Spot.Y) * Range;
			const FVector Where = bPlanet ? Frame.GetPointAt(Plane.DirectionOf(Offset), 0.f) : Middle + FVector(Offset, 0.f);
			H = Ground.Contains(Where) ? Ground.HeightAt(Where) : -5000.f;
		}
	for (int32 J = 0; J < Size; ++J)
		for (int32 I = 0; I < Size; ++I)
		{
			const float Off = SpotOf(I, J).Size();
			if (Off > 1.f) continue;
			const int32 K = (J + 1) * N + I + 1;
			const float H = Heights[K], Across = Range * Step * 2.f;
			const FVector2D Slope((Heights[K + 1] - Heights[K - 1]) / Across, (Heights[K + N] - Heights[K - N]) / Across);
			FLinearColor C;
			if (H < 0.f) C = FMath::Lerp(FLinearColor(0.10f, 0.32f, 0.45f), FLinearColor(0.015f, 0.05f, 0.14f), FMath::Clamp(-H / 900.f, 0.f, 1.f));
			else // lit from the top left
				C = AShamanPlanetGround::GroundColor(H, 1.f / FMath::Sqrt(1.f + (float)Slope.SizeSquared())) * FMath::Clamp(1.f + 1.4f * (float)(Slope.X + Slope.Y), 0.55f, 1.6f);
			C.A = FMath::Clamp((1.f - Off) / Step, 0.f, 1.f);
			Out[J * Size + I] = C.GetClamped().ToFColor(true);
		}
}

// ---- Drawing ------------------------------------------------------------------------------------------------------------

bool AShamanHUD::GetMapPlace(const FVector2D& ScreenPos, FVector& Out) const
{
	if (HitTestPanel(ScreenPos).Part != EShamanPanelPart::Map || !Map.IsValid()) return false;
	Out = Map.ToWorld(this, (ScreenPos - PanelLayout.Map.GetCenter()) / (PanelLayout.Map.GetSize().X * 0.5f));
	return true;
}

void AShamanHUD::DrawDisc(const FVector2D& Centre, float Radius, const FLinearColor& Color)
{
	FCanvasNGonItem Disc(Centre, FVector2D(Radius, Radius), Radius > 20.f ? 64 : 10, Color);
	Disc.BlendMode = SE_BLEND_Translucent;
	Canvas->DrawItem(Disc);
}

void AShamanHUD::DrawMap(const AShamanCharacter* S, const AShamanPlayerController* PC, float UI, bool bRTS)
{
	constexpr int32 Size = 128;
	const FVector2D Centre = PanelLayout.Map.GetCenter();
	const float R = PanelLayout.Map.GetSize().X * 0.5f;

	// The middle is what the view looks at.
	const AShamanRTSCamera* Camera = bRTS && PC ? Cast<AShamanRTSCamera>(PC->GetViewTarget()) : nullptr;
	FVector ViewAt;
	FRotator ViewTurn = FRotator::ZeroRotator;
	if (PlayerOwner) PlayerOwner->GetPlayerViewPoint(ViewAt, ViewTurn);
	const FVector Middle = Camera ? Camera->GetRig().Focus : S->GetActorLocation(), Up = FShamanSpace::GetUp(this, Middle);
	FVector Forward = ViewTurn.Vector();
	if (FMath::Abs(FVector::DotProduct(Forward, Up)) > 0.98f) Forward = ViewTurn.Quaternion().GetUpVector(); // looking straight down
	Map = FShamanMinimap::Make(this, Middle, Forward, MapZoom);

	// The ground is painted again when the view has moved (15 times a second at most), and now and then for what spells did to it.
	const double Now = GetWorld()->GetRealTimeSeconds(), Since = Now - MapPicturedAt;
	if (Since > 1.0 || (Since > 1.0 / 15.0 && !Map.LooksLike(this, MapPictured)) || !MapPicture || Map.Range != MapPictured.Range)
	{
		if (!MapPicture)
		{
			MapPicture = UTexture2D::CreateTransient(Size, Size, PF_B8G8R8A8);
			if (MapPicture) { MapPicture->Filter = TF_Bilinear; MapPicture->AddressX = MapPicture->AddressY = TA_Clamp; MapPicture->UpdateResource(); }
		}
		TArray<FColor> Pixels;
		Map.Paint(this, Size, Pixels);
		if (MapPicture)
		{
			FUpdateTextureRegion2D* Region = new FUpdateTextureRegion2D(0, 0, 0, 0, Size, Size);
			uint8* Data = (uint8*)FMemory::Malloc(Pixels.Num() * sizeof(FColor));
			FMemory::Memcpy(Data, Pixels.GetData(), Pixels.Num() * sizeof(FColor));
			MapPicture->UpdateTextureRegions(0, 1, Region, Size * sizeof(FColor), sizeof(FColor), Data,
				[](uint8* Old, const FUpdateTextureRegion2D* OldRegion) { FMemory::Free(Old); delete OldRegion; });
		}
		MapPictured = Map;
		MapPicturedAt = Now;
	}
	DrawDisc(Centre, R + 1.f * UI, FLinearColor(0.13f, 0.07f, 0.02f, 1.f));
	if (MapPicture) DrawTexture(MapPicture, Centre.X - R + 2.f * UI, Centre.Y - R + 2.f * UI, 2.f * R - 4.f * UI, 2.f * R - 4.f * UI, 0.f, 0.f, 1.f, 1.f);

	const float Inside = R - 4.f * UI;
	const int32 Mine = S->GetTribeId();
	auto SpotOf = [&](const AActor* A, FVector2D& Out)
	{
		if (!Map.ToMap(this, A->GetActorLocation(), Out)) return false;
		Out = Centre + Out * Inside;
		return true;
	};
	FVector2D At;
	for (TActorIterator<ABuildingActor> It(GetWorld()); It; ++It)
	{
		if (!IsValid(*It) || !SpotOf(*It, At)) continue;
		const FLinearColor C = ShamanVisuals::GetTeamColor(this, It->TribeId, Mine);
		if (It->IsReincarnationSite()) // a ring
		{
			DrawDisc(At, 5.f * UI, FLinearColor::White);
			DrawDisc(At, 3.8f * UI, C);
			DrawDisc(At, 2.f * UI, FLinearColor::White);
			continue;
		}
		const float Half = 2.6f * UI;
		DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.8f), At.X - Half - 1.f, At.Y - Half - 1.f, 2.f * Half + 2.f, 2.f * Half + 2.f);
		DrawRect(It->IsUnderConstruction() ? C * 0.55f + FLinearColor(0.f, 0.f, 0.f, 0.45f) : C, At.X - Half, At.Y - Half, 2.f * Half, 2.f * Half);
	}
	for (TActorIterator<AMonumentActor> It(GetWorld()); It; ++It) // where incense forms
		if (IsValid(*It) && SpotOf(*It, At))
		{
			DrawDisc(At, 3.8f * UI, FLinearColor(0.f, 0.f, 0.f, 0.8f));
			DrawDisc(At, 2.8f * UI, It->IsTeacher() ? (It->IsSpent() ? FLinearColor(0.5f, 0.48f, 0.42f) : FLinearColor(1.f, 0.85f, 0.2f)) : FLinearColor(0.62f, 0.2f, 1.f)); // gold: a Vault with something to teach
		}
	for (TActorIterator<AShamanVehicle> It(GetWorld()); It; ++It) // a hull seen from the side
		if (IsValid(*It) && It->IsAlive() && SpotOf(*It, At))
		{
			if (It->Flies()) // round from above
			{
				DrawDisc(At, 3.8f * UI, FLinearColor(0.f, 0.f, 0.f, 0.85f));
				DrawDisc(At, 2.9f * UI, It->GetAboard().Num() > 0 ? ShamanVisuals::GetTeamColor(this, It->GetTribeId(), Mine) : FLinearColor(0.75f, 0.72f, 0.65f));
				continue;
			}
			DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.85f), At.X - 5.f * UI, At.Y - 2.4f * UI, 10.f * UI, 4.8f * UI);
			DrawRect(It->GetAboard().Num() > 0 ? ShamanVisuals::GetTeamColor(this, It->GetTribeId(), Mine) : FLinearColor(0.75f, 0.72f, 0.65f), At.X - 4.f * UI, At.Y - 1.4f * UI, 8.f * UI, 2.8f * UI);
		}
	const AShamanUnitBase* Shamans[8] = {};
	int32 NumShamans = 0;
	for (TActorIterator<AShamanUnitBase> It(GetWorld()); It; ++It)
	{
		const AShamanUnitBase* U = *It;
		if (!IsValid(U) || !U->IsAlive() || U->IsHidden() || U->IsInsideBuilding()) continue; // invisible enemies are hidden
		if (U->IsShaman()) { if (NumShamans < UE_ARRAY_COUNT(Shamans)) Shamans[NumShamans++] = U; continue; }
		if (!SpotOf(U, At)) continue;
		const float Half = 1.3f * UI;
		DrawRect(U->GetTribeId() < 0 ? FLinearColor(0.85f, 0.85f, 0.8f) : ShamanVisuals::GetTeamColor(this, U->GetTribeId(), Mine), At.X - Half, At.Y - Half, 2.f * Half, 2.f * Half);
	}
	for (int32 i = 0; i < NumShamans; ++i) // on top of everybody else
		if (SpotOf(Shamans[i], At))
		{
			DrawDisc(At, 3.8f * UI, FLinearColor::White);
			DrawDisc(At, 2.7f * UI, ShamanVisuals::GetTeamColor(this, Shamans[i]->GetTribeId(), Mine));
		}

	// A raid on the player: a red spot with a ring running out from it, twice a second. Beyond the map, at its edge.
	if (bRaid)
	{
		const bool bOnMap = Map.ToMapOrEdge(this, RaidAt, At);
		At = Centre + At * (bOnMap ? Inside : Inside - 5.f * UI);
		const float Beat = (float)FMath::Fmod(Now * 2.0, 1.0);
		const float Ring = (5.f + 9.f * Beat) * UI;
		constexpr int32 Sides = 20;
		for (int32 i = 0; i < Sides; ++i)
		{
			const float A0 = 2.f * PI * i / Sides, A1 = 2.f * PI * (i + 1) / Sides;
			AHUD::DrawLine(At.X + FMath::Cos(A0) * Ring, At.Y + FMath::Sin(A0) * Ring, At.X + FMath::Cos(A1) * Ring, At.Y + FMath::Sin(A1) * Ring, FLinearColor(1.f, 0.12f, 0.05f, 1.f - 0.7f * Beat), 2.2f * UI);
		}
		DrawDisc(At, 4.6f * UI, FLinearColor::White);
		DrawDisc(At, 3.6f * UI, FLinearColor(1.f, 0.05f, 0.02f));
	}

	// Where the view is: narrow by the viewer, wide away from them.
	const FVector2D View[] = { { -5.f, 6.f }, { 5.f, 6.f }, { 11.f, -9.f }, { -11.f, -9.f } };
	for (int32 i = 0; i < 4; ++i)
	{
		const FVector2D A = Centre + View[i] * UI, B = Centre + View[(i + 1) % 4] * UI;
		AHUD::DrawLine(A.X, A.Y, B.X, B.Y, FLinearColor(1.f, 1.f, 1.f, 0.9f), 1.2f * UI);
	}
}
