#include "Characters/UnitRow.h"

int32 FUnitRow::ApplyLevel(int32 Level)
{
	Level = FMath::Clamp(Level, 0, Upgrades.Num());
	auto Take = [](float& Value, float New) { if (New > 0.f) Value = New; };
	for (int32 i = 0; i < Level; ++i)
	{
		const FUnitLevel& L = Upgrades[i];
		Take(MaxHealth, L.MaxHealth);
		Take(MeleeDamage, L.MeleeDamage);
		Take(RangedDamage, L.RangedDamage);
		Take(RangedRange, L.RangedRange);
		Take(PreachRadius, L.PreachRadius);
		Take(DamageTaken, L.DamageTaken);
		Take(SteadyBelow, L.SteadyBelow);
		bFearless |= L.bFearless;
		bShield |= L.bShield;
	}
	return Level;
}
