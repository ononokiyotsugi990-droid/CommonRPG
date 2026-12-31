// SPDX-License-Identifier: MPL-2.0
#include "CharacterAugments.h"

void FCharacterAugmentSpec::Apply(FCharacterDerivedStats& Stats) const
{
    // A full brace carries the unsupported load and transfers leg force to the grip.
    const float Brace = FMath::Clamp(LegSupportBonus / 45.f, 0.f, 1.f);
    const float Support = FMath::Clamp(Stats.LegSupport + LegSupportBonus, 0.f, 100.f);
    const float Relief = Brace * Stats.SupportDeficit;
    Stats.SingleHandLiftKg = FMath::Clamp(Stats.SingleHandLiftKg + 4 * Relief +
        .048f * (Support - Stats.LegSupport), 3.f, 24.f);
    Stats.LegSupport = Support;
    Stats.SupportDeficit -= Relief;
    Stats.bTopHeavyImbalance &= Stats.SupportDeficit > .35f;
    Stats.BalanceScore = FMath::Min(100.f, Stats.BalanceScore + 42 * Relief);
    const float Agility = FMath::Clamp(Stats.Agility + AgilityDelta, 0.f, 100.f);
    Stats.JumpMultiplier = FMath::Clamp(Stats.JumpMultiplier + .003f * (Agility - Stats.Agility)
        + .1f * Relief, .65f, 1.25f);
    Stats.Agility = Agility;
    Stats.MoveSpeedMultiplier = 1 + .006f * (Agility - 50);
}
