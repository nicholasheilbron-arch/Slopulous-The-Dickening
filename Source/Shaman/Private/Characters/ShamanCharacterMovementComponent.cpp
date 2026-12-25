#include "Characters/ShamanCharacterMovementComponent.h"
#include "Terrain/ShamanTerrainSubsystem.h"
#include "GameFramework/Character.h"
#include "GameFramework/PhysicsVolume.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"

UShamanCharacterMovementComponent::UShamanCharacterMovementComponent()
{
}

FVector UShamanCharacterMovementComponent::GetCharacterUp() const
{
	return bPlanetActive && UpdatedComponent ? Frame.GetUp(UpdatedComponent->GetComponentLocation()) : FVector::UpVector;
}

void UShamanCharacterMovementComponent::BeginPlay()
{
	Super::BeginPlay();
	RefreshPlanet();
}

void UShamanCharacterMovementComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	RefreshPlanet();
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
}

void UShamanCharacterMovementComponent::RefreshPlanet()
{
	UShamanTerrainSubsystem* T = UShamanTerrainSubsystem::Get(this);
	const bool bNow = T && T->IsPlanetActive();
	if (bNow) { Frame = T->GetPlanetFrame(); Terrain = T; }
	if (bNow == bPlanetActive) return;
	bPlanetActive = bNow;
	if (bPlanetActive)
	{
		// One definition of "walkable" on planets: the terrain's MaxWalkableSlopeDeg (also used by ITerrainQuery,
		// AI paths and the start-site search). The engine default (44.77 deg) made slopes the terrain reports as
		// walkable (up to 50 deg) unclimbable, which cut off many mountain tops.
		FlatWalkableFloorAngle = GetWalkableFloorAngle();
		SetWalkableFloorAngle(FMath::Clamp(T->GetPlanetSettings().MaxWalkableSlopeDeg, 0.f, 89.f));
		// RVO avoidance is 2D (world XY) and the navmesh is Z-up: neither is valid on a sphere.
		if (bUseRVOAvoidance) SetAvoidanceEnabled(false);
		if (MovementMode == MOVE_Walking || MovementMode == MOVE_NavWalking) SetMovementMode(MOVE_Walking);
		else if (MovementMode == MOVE_Falling) SetMovementMode(MOVE_Falling);
	}
	else
	{
		Terrain.Reset();
		if (FlatWalkableFloorAngle >= 0.f) SetWalkableFloorAngle(FlatWalkableFloorAngle);
		if (IsPlanetMode(EShamanCustomMove::PlanetWalk)) SetMovementMode(MOVE_Walking);
		else if (IsPlanetMode(EShamanCustomMove::PlanetFall)) SetMovementMode(MOVE_Falling);
	}
}

// ---- Mode mapping -----------------------------------------------------------------------------------------------

void UShamanCharacterMovementComponent::SetMovementMode(EMovementMode NewMovementMode, uint8 NewCustomMode)
{
	if (bPlanetActive)
	{
		if (NewMovementMode == MOVE_Walking || NewMovementMode == MOVE_NavWalking)
		{
			NewMovementMode = MOVE_Custom; NewCustomMode = (uint8)EShamanCustomMove::PlanetWalk;
		}
		else if (NewMovementMode == MOVE_Falling)
		{
			NewMovementMode = MOVE_Custom; NewCustomMode = (uint8)EShamanCustomMove::PlanetFall;
		}
	}
	Super::SetMovementMode(NewMovementMode, NewCustomMode);
}

bool UShamanCharacterMovementComponent::IsMovingOnGround() const
{
	return IsPlanetMode(EShamanCustomMove::PlanetWalk) || Super::IsMovingOnGround();
}

bool UShamanCharacterMovementComponent::IsFalling() const
{
	return IsPlanetMode(EShamanCustomMove::PlanetFall) || Super::IsFalling();
}

float UShamanCharacterMovementComponent::GetMaxSpeed() const
{
	if (IsPlanetMode(EShamanCustomMove::PlanetWalk) || IsPlanetMode(EShamanCustomMove::PlanetFall))
		return IsCrouching() ? MaxWalkSpeedCrouched : MaxWalkSpeed;
	return Super::GetMaxSpeed();
}

float UShamanCharacterMovementComponent::GetMaxBrakingDeceleration() const
{
	if (IsPlanetMode(EShamanCustomMove::PlanetWalk)) return BrakingDecelerationWalking;
	if (IsPlanetMode(EShamanCustomMove::PlanetFall)) return BrakingDecelerationFalling;
	return Super::GetMaxBrakingDeceleration();
}

bool UShamanCharacterMovementComponent::DoJump(bool bReplayingMoves, float DeltaTime)
{
	if (!bPlanetActive) return Super::DoJump(bReplayingMoves, DeltaTime);
	if (!CharacterOwner || !CharacterOwner->CanJump()) return false;
	const FVector Up = GetCharacterUp();
	Velocity = FVector::VectorPlaneProject(Velocity, Up) + Up * JumpZVelocity;
	SetMovementMode(MOVE_Falling);
	return true;
}

FVector UShamanCharacterMovementComponent::ConstrainInputAcceleration(const FVector& InputAcceleration) const
{
	if (!bPlanetActive) return Super::ConstrainInputAcceleration(InputAcceleration);
	// Walking/falling units ignore "vertical" input; vertical is radial here.
	return FVector::VectorPlaneProject(InputAcceleration, GetCharacterUp());
}

bool UShamanCharacterMovementComponent::IsWalkable(const FHitResult& Hit) const
{
	if (!bPlanetActive) return Super::IsWalkable(Hit);
	if (!Hit.IsValidBlockingHit()) return false;
	return FVector::DotProduct(Hit.ImpactNormal, Frame.GetUp(Hit.ImpactPoint)) >= GetWalkableFloorZ() - KINDA_SMALL_NUMBER;
}

FVector UShamanCharacterMovementComponent::ComputeSlideVector(const FVector& Delta, const float Time, const FVector& Normal, const FHitResult& Hit) const
{
	// The base CMC version limits world-Z "slope boosting"; on planets use the plain plane projection.
	return bPlanetActive ? UMovementComponent::ComputeSlideVector(Delta, Time, Normal, Hit) : Super::ComputeSlideVector(Delta, Time, Normal, Hit);
}

void UShamanCharacterMovementComponent::TwoWallAdjust(FVector& Delta, const FHitResult& Hit, const FVector& OldHitNormal) const
{
	if (bPlanetActive) UMovementComponent::TwoWallAdjust(Delta, Hit, OldHitNormal);
	else Super::TwoWallAdjust(Delta, Hit, OldHitNormal);
}

// ---- Rotation -----------------------------------------------------------------------------------------------------

FQuat UShamanCharacterMovementComponent::GetUprightQuat(const FVector& Up) const
{
	const FQuat Cur = UpdatedComponent->GetComponentQuat();
	FVector Fwd = FVector::VectorPlaneProject(Cur.GetForwardVector(), Up);
	if (Fwd.SizeSquared() < 1e-4f) Fwd = FVector::VectorPlaneProject(-Cur.GetUpVector(), Up); // was looking straight up/down
	if (Fwd.SizeSquared() < 1e-4f) return Cur;
	return FRotationMatrix::MakeFromXZ(Fwd.GetSafeNormal(), Up).ToQuat();
}

void UShamanCharacterMovementComponent::PhysicsRotation(float DeltaTime)
{
	if (!bPlanetActive) { Super::PhysicsRotation(DeltaTime); return; }
	if (!HasValidData() || (!CharacterOwner->Controller && !bRunPhysicsWithNoController)) return;
	if (MovementMode == MOVE_None) return;

	const FVector Up = GetCharacterUp();
	const FQuat Cur = UpdatedComponent->GetComponentQuat();
	const FQuat Upright = GetUprightQuat(Up);
	const FVector CurFwd = Upright.GetForwardVector();

	FVector DesiredFwd = CurFwd;
	if (bOrientRotationToMovement)
	{
		const FVector A = FVector::VectorPlaneProject(Acceleration, Up);
		if (A.SizeSquared() > KINDA_SMALL_NUMBER) DesiredFwd = A.GetSafeNormal();
	}
	else if (bUseControllerDesiredRotation && CharacterOwner->Controller)
	{
		const FVector C = FVector::VectorPlaneProject(CharacterOwner->Controller->GetDesiredRotation().Vector(), Up);
		if (C.SizeSquared() > KINDA_SMALL_NUMBER) DesiredFwd = C.GetSafeNormal();
	}

	// Turn around Up by at most RotationRate.Yaw * dt (negative rate = instant, like the base CMC).
	const float MaxDeg = GetDeltaRotation(DeltaTime).Yaw;
	const float Cos = FMath::Clamp(FVector::DotProduct(CurFwd, DesiredFwd), -1.f, 1.f);
	const float AngleDeg = FMath::RadiansToDegrees(FMath::Acos(Cos));
	FVector NewFwd = DesiredFwd;
	if (AngleDeg > MaxDeg && MaxDeg >= 0.f)
	{
		const float Sign = FVector::DotProduct(FVector::CrossProduct(CurFwd, DesiredFwd), Up) >= 0.f ? 1.f : -1.f;
		NewFwd = CurFwd.RotateAngleAxis(Sign * MaxDeg, Up);
	}
	const FQuat NewQuat = FRotationMatrix::MakeFromXZ(NewFwd, Up).ToQuat();
	if (!NewQuat.Equals(Cur, 1e-5f))
		MoveUpdatedComponent(FVector::ZeroVector, NewQuat, /*bSweep*/ false);
}

// ---- Planet physics -------------------------------------------------------------------------------------------------

void UShamanCharacterMovementComponent::PhysCustom(float DeltaTime, int32 Iterations)
{
	if (!bPlanetActive)
	{
		// Planet went away while in a planet mode: fall back to standard physics.
		if (IsPlanetMode(EShamanCustomMove::PlanetWalk)) SetMovementMode(MOVE_Walking);
		else if (IsPlanetMode(EShamanCustomMove::PlanetFall)) SetMovementMode(MOVE_Falling);
		else Super::PhysCustom(DeltaTime, Iterations);
		return;
	}
	if (IsPlanetMode(EShamanCustomMove::PlanetWalk)) PhysPlanetWalk(DeltaTime, Iterations);
	else if (IsPlanetMode(EShamanCustomMove::PlanetFall)) PhysPlanetFall(DeltaTime, Iterations);
	else Super::PhysCustom(DeltaTime, Iterations);
}

bool UShamanCharacterMovementComponent::SweepFloor(const FVector& Location, const FQuat& Rotation, const FVector& Up, float Distance, FHitResult& OutHit) const
{
	const UCapsuleComponent* Capsule = CharacterOwner ? CharacterOwner->GetCapsuleComponent() : nullptr;
	if (!Capsule) return false;
	// Slightly thinner capsule (same bottom point) so walls next to the unit are not reported as floor.
	const float Radius = Capsule->GetScaledCapsuleRadius() * 0.9f;
	const float HalfHeight = FMath::Max(Capsule->GetScaledCapsuleHalfHeight(), Radius);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(ShamanPlanetFloor), false, CharacterOwner);
	FCollisionResponseParams Response;
	UpdatedPrimitive->InitSweepCollisionParams(Params, Response);
	// Start the sweep MaxStepHeight above the capsule so a unit slightly embedded in the ground (mesh above the
	// analytic surface, terrain raised under it) still finds the floor instead of reporting a start-penetration.
	const float Lift = FMath::Max(MaxStepHeight, 10.f);
	const bool bHit = GetWorld()->SweepSingleByChannel(OutHit, Location + Up * Lift, Location - Up * Distance, Rotation,
		UpdatedComponent->GetCollisionObjectType(), FCollisionShape::MakeCapsule(Radius, HalfHeight), Params, Response);
	if (!bHit || OutHit.bStartPenetrating) return false;
	OutHit.Distance -= Lift; // gap below the capsule's current position (negative = embedded)
	return true;
}

float UShamanCharacterMovementComponent::GetAnalyticGroundRadius(const FVector& Location) const
{
	const UShamanTerrainSubsystem* T = Terrain.Get();
	if (!T || !T->IsPlanetActive()) return -1.f;
	return Frame.Radius + T->GetTerrainHeight(Location); // height-only query (cheap; called every movement step)
}

float UShamanCharacterMovementComponent::GetSlopeClearance(const FVector& Location) const
{
	const UShamanTerrainSubsystem* T = Terrain.Get();
	if (!T || !T->IsPlanetActive() || !CharacterOwner) return 0.f;
	const FTerrainSample S = T->QueryTerrain(Location);
	const float Cos = FMath::Clamp((float)FVector::DotProduct(S.Normal, S.Up), 0.4f, 1.f);
	return S.bValid ? CharacterOwner->GetCapsuleComponent()->GetScaledCapsuleRadius() * (1.f / Cos - 1.f) : 0.f;
}

bool UShamanCharacterMovementComponent::IsSeaAt(const FVector& Location) const
{
	const UShamanTerrainSubsystem* T = Terrain.Get();
	return T && T->IsDrowningDepth(Location);
}

bool UShamanCharacterMovementComponent::LeadsIntoSea(const FVector& Location, const FVector& Direction) const
{
	const UShamanTerrainSubsystem* T = Terrain.Get();
	if (!T) return false;
	if (T->IsOffLimitsWater(Location)) return true;
	// A bank too steep to stand on: who steps over its edge ends up at its foot.
	constexpr float Stride = 50.f;
	const float FloorZ = FMath::Clamp(GetWalkableFloorZ(), 0.1f, 1.f);
	const float SteepDrop = Stride * FMath::Sqrt(1.f - FloorZ * FloorZ) / FloorZ;
	float Height = T->GetTerrainHeight(Location);
	for (int32 i = 1; i <= 12; ++i)
	{
		const FVector Next = Location + Direction * (Stride * i);
		const float Below = T->GetTerrainHeight(Next);
		if (Height - Below < SteepDrop) return false;
		if (T->IsOffLimitsWater(Next)) return true;
		Height = Below;
	}
	return false;
}

bool UShamanCharacterMovementComponent::KeepAshore(const FVector& Start, const FVector& Up, FVector& Delta) const
{
	// Only walking is stopped: whoever is flung along the ground faster than they could walk goes in.
	if (Velocity.SizeSquared() > FMath::Square(GetMaxSpeed() * 1.25f + 50.f)) return false;
	// Look a little ahead, so that the feet stop before the waterline and not on it.
	const FVector Way = Delta.GetSafeNormal();
	// Pushed past the waterline, but not so deep that it drowns: it can walk out, towards higher ground only.
	const UShamanTerrainSubsystem* Water = Terrain.Get();
	if (Water && Water->IsOffLimitsWater(Start) && Water->GetTerrainHeight(Start + Way * 25.f) > Water->GetTerrainHeight(Start)) return false;
	if (!LeadsIntoSea(Start + Delta + Way * 15.f, Way)) return false;
	const UShamanTerrainSubsystem* T = Terrain.Get();
	FVector Side = FVector::CrossProduct(Up, FMath::Abs(Up.Z) < 0.9f ? FVector::UpVector : FVector::ForwardVector).GetSafeNormal();
	const FVector Other = FVector::CrossProduct(Up, Side);
	constexpr float Probe = 60.f;
	const FVector Edge = Start + Way * 50.f; // the bank may begin just ahead
	const FVector Inland = (Side * (T->GetTerrainHeight(Edge + Side * Probe) - T->GetTerrainHeight(Edge - Side * Probe))
		+ Other * (T->GetTerrainHeight(Edge + Other * Probe) - T->GetTerrainHeight(Edge - Other * Probe))).GetSafeNormal();
	const double Out = FVector::DotProduct(Delta, Inland);
	const FVector Along = Out < 0.0 ? Delta - Inland * Out : FVector::ZeroVector;
	Delta = !Along.IsNearlyZero() && !LeadsIntoSea(Start + Along + Along.GetSafeNormal() * 5.f, Along.GetSafeNormal()) ? Along : FVector::ZeroVector;
	return true;
}

bool UShamanCharacterMovementComponent::RescueFromBelowGround()
{
	const FVector Loc = UpdatedComponent->GetComponentLocation();
	const float GroundR = GetAnalyticGroundRadius(Loc);
	if (GroundR < 0.f) return false;
	const float HalfHeight = CharacterOwner->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	const float BottomR = Frame.GetDistanceFromCenter(Loc) - HalfHeight;
	if (BottomR >= GroundR - FallThroughTolerance) return false;
	// Below the terrain (collision not built yet, or the ground was raised under us): put the unit back on top.
	const FVector Up = Frame.GetUp(Loc);
	UpdatedComponent->SetWorldLocationAndRotation(Frame.Center + Up * (GroundR + HalfHeight + GetSlopeClearance(Loc) + 5.f), GetUprightQuat(Up), false, nullptr, ETeleportType::TeleportPhysics);
	Velocity = FVector::VectorPlaneProject(Velocity, Up);
	++GroundRescues;
	return true;
}

void UShamanCharacterMovementComponent::SlideTangent(const FVector& Delta, float RemainingTime, const FHitResult& Hit, const FVector& Up)
{
	FVector Normal = Hit.Normal;
	const float NUp = FVector::DotProduct(Normal, Up);
	// Do not climb unwalkable slopes: treat them as vertical walls (like the base CMC, but with radial up). Going down one is
	// fine: who falls onto a cliff slides off it, and never hangs there.
	const bool bUphill = FVector::DotProduct(FVector::VectorPlaneProject(Delta, Normal), Up) > 0.f;
	if (bUphill && NUp > 0.f && NUp < GetWalkableFloorZ())
	{
		const FVector Flat = FVector::VectorPlaneProject(Normal, Up);
		if (Flat.SizeSquared() > KINDA_SMALL_NUMBER) Normal = Flat.GetSafeNormal();
	}
	FHitResult SlideHit = Hit;
	UMovementComponent::SlideAlongSurface(Delta, RemainingTime, Normal, SlideHit, false); // impact already handled by the caller
}

void UShamanCharacterMovementComponent::ClimbSlope(const FVector& Delta, const FVector& Normal, const FVector& Up)
{
	// As far as sliding along the slope would take it, but in the direction it walks: a slide leads downhill whenever a unit
	// crosses a slope at an angle, and off the side of a ramp.
	const FVector Way = FVector::VectorPlaneProject(Delta, Up).GetSafeNormal();
	const double Length = FVector::VectorPlaneProject(FVector::VectorPlaneProject(Delta, Normal), Up).Size();
	if (Way.IsNearlyZero() || Length < KINDA_SMALL_NUMBER) return;
	const FVector Flat = Way * Length, Along = Flat - Up * (FVector::DotProduct(Flat, Normal) / FVector::DotProduct(Normal, Up));
	FHitResult Next(1.f);
	SafeMoveUpdatedComponent(Along, GetUprightQuat(Up), true, Next);
	if (Next.IsValidBlockingHit()) SlideTangent(Along, 1.f - Next.Time, Next, Up);
}

void UShamanCharacterMovementComponent::PhysPlanetWalk(float DeltaTime, int32 Iterations)
{
	if (DeltaTime < MIN_TICK_TIME || !CharacterOwner || !UpdatedComponent) return;

	float RemainingTime = DeltaTime;
	while (RemainingTime >= MIN_TICK_TIME && Iterations < MaxSimulationIterations && CharacterOwner)
	{
		++Iterations;
		const float Step = GetSimulationTimeStep(RemainingTime, Iterations);
		RemainingTime -= Step;

		const FVector Start = UpdatedComponent->GetComponentLocation();
		const FVector Up = Frame.GetUp(Start);
		Acceleration = FVector::VectorPlaneProject(Acceleration, Up);
		const bool bInSea = IsSeaAt(Start);
		if (bInSea) Acceleration = FVector::ZeroVector; // nobody can swim: who ended up in there stays, and drowns
		Velocity = FVector::VectorPlaneProject(Velocity, Up);
		if (!HasAnimRootMotion() && !CurrentRootMotion.HasOverrideVelocity())
			CalcVelocity(Step, GroundFriction, false, GetMaxBrakingDeceleration());
		Velocity = FVector::VectorPlaneProject(Velocity, Up);

		FVector Delta = Velocity * Step;
		if (!bInSea && !Delta.IsNearlyZero() && KeepAshore(Start, Up, Delta)) Velocity = Delta / Step;
		if (!Delta.IsNearlyZero())
		{
			FHitResult Hit(1.f);
			SafeMoveUpdatedComponent(Delta, GetUprightQuat(Up), true, Hit);
			if (Hit.IsValidBlockingHit())
			{
				HandleImpact(Hit, Step, Delta);
				if (!Hit.bStartPenetrating && IsWalkable(Hit) && FVector::DotProduct(Hit.Normal, Up) >= GetWalkableFloorZ()) ClimbSlope(Delta * (1.f - Hit.Time), Hit.Normal, Up);
				else SlideTangent(Delta, 1.f - Hit.Time, Hit, Up);
				// Like PhysWalking: velocity follows what the move actually achieved (no speed kept into walls).
				if (Step > KINDA_SMALL_NUMBER)
					Velocity = FVector::VectorPlaneProject((UpdatedComponent->GetComponentLocation() - Start) / Step, Up);
			}
		}

		// Stick to the ground under the new position (follows curvature and slopes).
		const FVector Loc = UpdatedComponent->GetComponentLocation();
		const FVector NewUp = Frame.GetUp(Loc);
		const FQuat Rot = GetUprightQuat(NewUp);
		const float ProbeDist = MaxStepHeight + GroundSnapDistance;
		FHitResult Floor;
		if (SweepFloor(Loc, Rot, NewUp, ProbeDist, Floor))
		{
			if (!IsWalkable(Floor))
			{
				SetMovementMode(MOVE_Falling); // too steep: slide off under gravity
				StartNewPhysics(RemainingTime, Iterations);
				return;
			}
			const float Gap = Floor.Distance; // travel until contact (negative = embedded; moves up)
			if (FMath::Abs(Gap - 2.f) > 0.5f)
			{
				FHitResult Adjust;
				SafeMoveUpdatedComponent(-NewUp * (Gap - 2.f), Rot, true, Adjust);
			}
			else if (!UpdatedComponent->GetComponentQuat().Equals(Rot, 1e-4f))
			{
				MoveUpdatedComponent(FVector::ZeroVector, Rot, false);
			}
		}
		else
		{
			// No collision floor in range. Collision may not be built here yet: use the analytic ground.
			const float GroundR = GetAnalyticGroundRadius(Loc);
			const float HalfHeight = CharacterOwner->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
			const float BottomR = Frame.GetDistanceFromCenter(Loc) - HalfHeight;
			if (GroundR >= 0.f && BottomR - GroundR <= ProbeDist)
			{
				UpdatedComponent->SetWorldLocationAndRotation(Frame.Center + NewUp * (GroundR + HalfHeight + GetSlopeClearance(Loc) + 2.f), Rot);
			}
			else
			{
				SetMovementMode(MOVE_Falling);
				StartNewPhysics(RemainingTime, Iterations);
				return;
			}
		}
		RescueFromBelowGround();
	}
}

void UShamanCharacterMovementComponent::PhysPlanetFall(float DeltaTime, int32 Iterations)
{
	if (DeltaTime < MIN_TICK_TIME || !CharacterOwner || !UpdatedComponent) return;

	float RemainingTime = DeltaTime;
	while (RemainingTime >= MIN_TICK_TIME && Iterations < MaxSimulationIterations && CharacterOwner)
	{
		++Iterations;
		const float Step = GetSimulationTimeStep(RemainingTime, Iterations);
		RemainingTime -= Step;

		const FVector Up = Frame.GetUp(UpdatedComponent->GetComponentLocation());
		// Radial gravity + limited air control in the tangent plane.
		const FVector AirAccel = FVector::VectorPlaneProject(Acceleration, Up) * AirControl;
		Velocity += (AirAccel - Up * PlanetGravity) * Step;
		const float Terminal = GetPhysicsVolume() ? GetPhysicsVolume()->TerminalVelocity : 4000.f;
		Velocity = Velocity.GetClampedToMaxSize(Terminal);

		const FVector Delta = Velocity * Step, Before = UpdatedComponent->GetComponentLocation();
		FHitResult Hit(1.f);
		SafeMoveUpdatedComponent(Delta, GetUprightQuat(Up), true, Hit);

		if (Hit.bStartPenetrating && FVector::DistSquared(Before, UpdatedComponent->GetComponentLocation()) < 0.01f * Delta.SizeSquared())
		{
			// Wedged into a steep hillside: it would hang there for ever. Out of it, and it slides down from there.
			const float Ground = GetAnalyticGroundRadius(Before), Half = CharacterOwner->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
			const float Free = Ground + Half + GetSlopeClearance(Before) + 5.f;
			if (Ground >= 0.f && Frame.GetDistanceFromCenter(Before) < Free)
			{
				UpdatedComponent->SetWorldLocation(Frame.Center + Up * Free, false, nullptr, ETeleportType::TeleportPhysics);
				Velocity = FVector::ZeroVector;
				++GroundRescues;
				continue;
			}
		}
		if (Hit.IsValidBlockingHit())
		{
			const FVector HitUp = Frame.GetUp(Hit.Location);
			if (IsWalkable(Hit) && FVector::DotProduct(Velocity, HitUp) <= 0.f)
			{
				Velocity = FVector::VectorPlaneProject(Velocity, HitUp);
				CharacterOwner->Landed(Hit); // while still falling, like the base ProcessLanded
				SetMovementMode(MOVE_Walking);
				StartNewPhysics(RemainingTime, Iterations);
				return;
			}
			HandleImpact(Hit, Step, Delta);
			SlideTangent(Delta, 1.f - Hit.Time, Hit, Up);
			// Drop the velocity component into the surface (no build-up while sliding on steep ground).
			Velocity = FVector::VectorPlaneProject(Velocity, Hit.Normal);
		}

		// Landed on analytic ground where collision is missing / rescue from below.
		const FVector Loc = UpdatedComponent->GetComponentLocation();
		const float GroundR = GetAnalyticGroundRadius(Loc);
		const float HalfHeight = CharacterOwner->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
		const FVector NewUp = Frame.GetUp(Loc);
		if (GroundR >= 0.f && FVector::DotProduct(Velocity, NewUp) <= 0.f
			&& Frame.GetDistanceFromCenter(Loc) - HalfHeight <= GroundR + 2.f)
		{
			FHitResult Fake;
			Fake.bBlockingHit = true;
			Fake.Location = Fake.ImpactPoint = Frame.Center + NewUp * GroundR;
			Fake.Normal = Fake.ImpactNormal = NewUp;
			RescueFromBelowGround();
			Velocity = FVector::VectorPlaneProject(Velocity, NewUp);
			CharacterOwner->Landed(Fake);
			SetMovementMode(MOVE_Walking);
			StartNewPhysics(RemainingTime, Iterations);
			return;
		}
	}
}
