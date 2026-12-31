// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "CharacterPreset.h"

// Evaluate returns innate stats. Equipment can modify a disposable copy.
struct CHARACTERCORE_API FCharacterDerivedStats
{
    float Strength, Agility, Physique, Presence, BlendIn, BalanceScore;
    bool bTopHeavyImbalance;
    float SingleHandLiftKg, MoveSpeedMultiplier, JumpMultiplier;
    float LegSupport, LongestArmRatio, SupportDeficit;
    static FCharacterDerivedStats Evaluate(const FCharacterPreset& Preset, const FCharacterSchema& Schema);
    bool operator==(const FCharacterDerivedStats&) const = default;
};

struct FCharacterTraitTag
{
    FName Id;
    FString Label;
};

struct CHARACTERCORE_API FCharacterTraitProfile
{
    TArray<FCharacterTraitTag> Tags;
    static FCharacterTraitProfile Describe(const FCharacterDerivedStats& Stats, bool CompleteLook);
    bool Has(FName Id) const;
    FString Summary() const;
};

enum class ENpcReaction : uint8 { Indifferent, Neutral, Favor, Wary };

struct CHARACTERCORE_API FNpcReactionResult
{
    ENpcReaction Reaction = ENpcReaction::Indifferent;
    int32 Score = 0;
    FString Reason;
    FString Label() const;
};

enum class ESocialApproach : uint8 { Persuade, Intimidate, BlendIn };

struct CHARACTERCORE_API FCharacterReputationState
{
    int32 Get(FName Group) const;
    void Change(FName Group, int32 Delta);
    void Reset() { Scores.Reset(); }
    const TMap<FName, int32>& GetScores() const { return Scores; }
private:
    TMap<FName, int32> Scores;
};

struct CHARACTERCORE_API FNpcSocialOutcome
{
    int32 Score = 0;
    bool bSuccess = false;
    int32 ReputationDelta = 0;
    FString Reason;
    FString Grade() const;
};

struct CHARACTERCORE_API FNpcPreferenceProfile
{
    FName Id;
    FString Name;
    TMap<FName, int32> Weights;
    int32 FavorAt = 3;
    int32 WaryAt = -3;
    FName FactionId;
    FNpcReactionResult React(const FCharacterTraitProfile& Traits) const;
};

CHARACTERCORE_API FNpcSocialOutcome EvaluateSocialAction(const FCharacterDerivedStats& Stats,
    const FCharacterTraitProfile& Traits, const FNpcPreferenceProfile& Npc,
    const FCharacterReputationState& Reputation, ESocialApproach Approach);

// Presentation only. No preset, scoring or capability API accepts this type.
struct FCharacterVisualNote
{
    TArray<FString> VisualTags;
    FString Impression;
    FString StyleNote;
};
