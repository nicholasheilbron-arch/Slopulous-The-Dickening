#pragma once
#include "CoreMinimal.h"

/**
 * Land Bridge shape (pure math, no world): a raised path from Start to End. Its deck runs in a straight ramp from the
 * ground height at Start to the ground height at End, never lower than MinDeckHeight (so it crosses water dry),
 * DeckHalfWidth to each side, then an embankment falls away at EmbankSlope (height per unit out) for at most Shoulder.
 * The ground becomes the higher of itself and that surface, so it only ever rises (hills on the way stay) and casting
 * the same bridge twice changes nothing.
 */
struct SHAMAN_API FLandBridgeShape
{
	FVector2D Start = FVector2D::ZeroVector;
	FVector2D End = FVector2D::ZeroVector;
	float StartHeight = 0.f;
	float EndHeight = 0.f;
	float DeckHalfWidth = 150.f;
	float Shoulder = 150.f;
	/** Embankment steepness: height lost per unit of distance out from the deck (1 = 45 degrees). */
	float EmbankSlope = 1.f;
	float MinDeckHeight = 30.f;
};

struct SHAMAN_API FLandBridgeRules
{
	/** 0..1 along the path of the point nearest P, and P's distance from the path's centre line. */
	static void Project(const FLandBridgeShape& S, const FVector2D& P, float& OutAlong01, float& OutSideDistance);
	/** Deck height at Along01 (the ramp, lifted to MinDeckHeight). */
	static float DeckHeight(const FLandBridgeShape& S, float Along01);
	/** Height of the bridge surface at P (deck, then embankment); false outside the strip. */
	static bool SurfaceHeight(const FLandBridgeShape& S, const FVector2D& P, float& OutHeight);
	/** Ground height at P after the bridge: the higher of CurrentHeight and the bridge surface (never lowered). */
	static float RaisedHeight(const FLandBridgeShape& S, const FVector2D& P, float CurrentHeight);
	/** Half of the whole affected strip (deck + shoulder). */
	static float ReachHalfWidth(const FLandBridgeShape& S) { return S.DeckHalfWidth + S.Shoulder; }
};
