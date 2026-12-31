// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "CharacterAugments.h"

struct FCharacterModTemplate
{
    FName Id;
    FCharacterPresetProposal Proposal;
};

struct CHARACTERCORE_API FCharacterModPack
{
    TArray<FCharacterAugmentSpec> Augments;
    TArray<FNpcPreferenceProfile> Npcs;
    TArray<FCharacterModTemplate> Templates;

    // Directory is a host-selected local import root. Failure leaves the caller's pack intact.
    bool Load(const FString& Directory, const FString& Leaf, const FCharacterSchema& Schema,
        TArray<FString>& Diagnostics);
};
