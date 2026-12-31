// SPDX-License-Identifier: MPL-2.0
#include "CharacterTraits.h"

FCharacterDerivedStats FCharacterDerivedStats::Evaluate(const FCharacterPreset& Preset, const FCharacterSchema& Schema)
{
    // Ignore parameters carried from other models until their controls are active again.
    auto Read = [&](FName Id, float Neutral = 0.f)
    {
        for (const auto& P : Schema.Parameters)
            if (P.Id == Id) return Preset.Values.FindRef(Id, Neutral);
        return Neutral;
    };
    const float Height = (Read("body.height_cm", 180) - 180) / 20;
    const float Build = Read("body.build") / 100;
    const float Shoulders = Read("body.shoulder_width") / 100;
    const float Arms = Read("body.arm_thickness") / 100;
    const float Waist = Read("body.waist") / 100;
    const float Legs = Read("body.leg_thickness") / 100;
    const float Stride = (Read("body.leg_length", 100) - 100) / 15;
    const float Left = Preset.ArmRatio(Schema, ECharacterBodySide::Left);
    const float Right = Preset.ArmRatio(Schema, ECharacterBodySide::Right);
    const float Upper = .45f * Build + .35f * Arms + .20f * Shoulders;
    const float Load = Upper + .15f * Waist;
    const float Deficit = FMath::Max(0.f, Load - Legs - .55f);
    auto Score = [](float V) { return FMath::Clamp(V, 0.f, 100.f); };

    FCharacterDerivedStats S{};
    S.SupportDeficit = Deficit;
    S.LongestArmRatio = FMath::Max(Left, Right);
    S.LegSupport = Score(50 + 50 * Legs);
    S.BalanceScore = Score(100 - 42 * FMath::Abs(Load - Legs) - 70 * FMath::Abs(Left - Right) - 8 * FMath::Abs(Stride));
    S.bTopHeavyImbalance = Deficit > .35f && Load > .3f;
    S.Strength = Score(50 + 40 * Upper + 10 * Legs);
    S.Physique = Score(50 + 20 * Build + 18 * Legs + 8 * Height - 4 * FMath::Abs(Waist));
    S.Presence = Score(50 + 23 * Height + 22 * Upper + 5 * Shoulders);
    S.BlendIn = Score(S.BalanceScore - 32 * FMath::Abs(Height) - 38 * FMath::Abs(Upper) - 15 * FMath::Abs(Waist));
    S.Agility = Score(50 - 15 * Height - 24 * Load + 6 * Legs + 5 * Stride - 15 * Deficit);

    // Unassisted lift depends on both force and the ability to brace it.
    S.SingleHandLiftKg = FMath::Clamp(10 + .24f * (S.Strength - 50) - 4 * Deficit, 3.f, 24.f);
    S.MoveSpeedMultiplier = 1 + .006f * (S.Agility - 50);
    S.JumpMultiplier = FMath::Clamp(1 + .003f * (S.Agility - 50) + .09f * Legs - .1f * Deficit, .65f, 1.25f);
    return S;
}

FCharacterTraitProfile FCharacterTraitProfile::Describe(const FCharacterDerivedStats& S, bool CompleteLook)
{
    FCharacterTraitProfile Profile;
    auto Add = [&](FName Id, const TCHAR* Label) { Profile.Tags.Add({Id, Label}); };
    if (S.bTopHeavyImbalance) Add("TopHeavy", TEXT("重心失衡·下肢承重偏弱"));
    if (S.Strength >= 75) Add("Strong", TEXT("力大势沉"));
    if (S.LegSupport >= 72) Add("Steady", TEXT("下肢稳健"));
    if (S.Agility >= 70) Add("Agile", TEXT("身手敏捷"));
    if (S.Physique <= 34) Add("Light", TEXT("轻盈"));
    if (S.Presence >= 78) Add("Imposing", TEXT("气场威慑"));
    if (S.BlendIn >= 80) Add("Blends", TEXT("匀称易融入"));
    if (S.LongestArmRatio >= 1.1f) Add("LongArm", TEXT("长臂灵巧"));
    if (S.BalanceScore >= 90) Add("Balanced", TEXT("比例协调"));
    if (CompleteLook) Add("Complete", TEXT("外观完整"));
    return Profile;
}

bool FCharacterTraitProfile::Has(FName Id) const
{
    return Tags.ContainsByPredicate([Id](const auto& Tag) { return Tag.Id == Id; });
}

FString FCharacterTraitProfile::Summary() const
{
    TArray<FString> Labels;
    for (const auto& Tag : Tags) Labels.Add(Tag.Label);
    return Labels.IsEmpty() ? TEXT("普通体态") : FString::Join(Labels, TEXT(" · "));
}

FString FNpcReactionResult::Label() const
{
    switch (Reaction)
    {
    case ENpcReaction::Favor: return TEXT("好感");
    case ENpcReaction::Wary: return TEXT("戒备");
    case ENpcReaction::Neutral: return TEXT("中立");
    default: return TEXT("无感");
    }
}

FNpcReactionResult FNpcPreferenceProfile::React(const FCharacterTraitProfile& Traits) const
{
    FNpcReactionResult Result;
    TArray<FString> Reasons;
    for (const auto& Tag : Traits.Tags)
    {
        const int32 Weight = Weights.FindRef(Tag.Id);
        if (!Weight) continue;
        Result.Score += Weight;
        Reasons.Add(FString(Weight > 0 ? TEXT("欣赏") : TEXT("介意")) + Tag.Label);
    }
    if (Reasons.IsEmpty()) Result.Reason = TEXT("没有特别在意的特征");
    else
    {
        Result.Reason = FString::Join(Reasons, TEXT("，"));
        Result.Reaction = Result.Score >= FavorAt ? ENpcReaction::Favor :
            Result.Score <= WaryAt ? ENpcReaction::Wary : ENpcReaction::Neutral;
    }
    return Result;
}

int32 FCharacterReputationState::Get(FName Group) const
{
    return FMath::Clamp(Scores.FindRef(Group), -100, 100);
}

void FCharacterReputationState::Change(FName Group, int32 Delta)
{
    if (!Group.IsNone())
        Scores.Add(Group, int32(FMath::Clamp<int64>(int64(Get(Group)) + Delta, -100, 100)));
}

FString FNpcSocialOutcome::Grade() const
{
    return Score >= 80 ? TEXT("把握很大") : Score >= 60 ? TEXT("有把握") : TEXT("把握不足");
}

FNpcSocialOutcome EvaluateSocialAction(const FCharacterDerivedStats& Stats, const FCharacterTraitProfile& Traits,
    const FNpcPreferenceProfile& Npc, const FCharacterReputationState& Reputation, ESocialApproach Approach)
{
    const auto Reaction = Npc.React(Traits);
    const int32 Standing = Reputation.Get(Npc.FactionId);
    FNpcSocialOutcome Result;
    float Base;
    switch (Approach)
    {
    case ESocialApproach::Intimidate:
        Base = .6f * Stats.Presence + .35f * Stats.Strength + (Traits.Has("Imposing") ? 10 : 0);
        Result.Reason = Traits.Has("Imposing") ? TEXT("气场与力量形成压迫") : TEXT("凭气场与力量施压");
        break;
    case ESocialApproach::BlendIn:
        Base = .8f * Stats.BlendIn + 2 * Reaction.Score + (Traits.Has("Blends") ? 5 : 0);
        Result.Reason = Traits.Has("Blends") ? TEXT("体态匀称，不引人注意") : TEXT("身形容易被注意");
        break;
    default:
        Base = 36 + .2f * Stats.BalanceScore + 4 * Reaction.Score - (Traits.Has("Imposing") ? 18 : 0);
        Result.Reason = Traits.Has("Imposing") ? TEXT("威压使人疏远") : Reaction.Reason;
        break;
    }
    Result.Score = FMath::Clamp(FMath::RoundToInt(Base) + FMath::Clamp(Standing, -30, 30), 0, 100);
    Result.bSuccess = Result.Score >= 60;
    // Coercion has a social cost even if it works. Report the actual bounded change.
    const int32 Reward = !Result.bSuccess || Approach == ESocialApproach::Intimidate ? -8 : 8;
    Result.ReputationDelta = FMath::Clamp(Standing + Reward, -100, 100) - Standing;
    return Result;
}
