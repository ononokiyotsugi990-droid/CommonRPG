// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "CharacterCapability.h"
#include "CharacterTraits.h"

enum class ECharacterAugmentSlot : uint8 { RightArm, BothArms, Legs };

// Transient equipment. The host supplies the catalog.
struct CHARACTERCORE_API FCharacterAugmentSpec
{
    FName Id;
    FString DisplayName;
    FName TierTag;
    ECharacterAugmentSlot Slot;
    TArray<FCharacterModifier> Modifiers;
    float LegSupportBonus = 0;
    float AgilityDelta = 0;
    FName GrantedTraitId;
    FString GrantedTraitLabel;

    void Apply(FCharacterDerivedStats& Stats) const;
};
