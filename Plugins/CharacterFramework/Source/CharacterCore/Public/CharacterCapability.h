// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "CharacterPreset.h"

enum class ECharacterBodyZone : uint8 { HeadNeck, Torso, LeftArm, RightArm, LeftLeg, RightLeg };

struct FCharacterModifier
{
    FName SourceId;
    ECharacterBodyZone TargetZone = ECharacterBodyZone::Torso;
    float OutputBonusKg = 0.f;
    bool bTransient = true;
};

struct FCharacterPartCapability
{
    float ReachCm = 0.f;
    float BaseOutputKg = 0.f;
    float EffectiveOutputKg = 0.f;
    TArray<FName> ActiveModifierSources;
    FString Reason;
};

class ICharacterCapabilityProvider
{
public:
    virtual ~ICharacterCapabilityProvider() = default;
    // ActorWorldScale includes stature and stance compensation.
    virtual FCharacterPartCapability Evaluate(const FCharacterPreset& Preset, const FCharacterSchema& Schema,
        FName Action, ECharacterBodySide Side, TConstArrayView<FCharacterModifier> ActiveModifiers,
        float RefArmChainCm, float ActorWorldScale) const = 0;
};
