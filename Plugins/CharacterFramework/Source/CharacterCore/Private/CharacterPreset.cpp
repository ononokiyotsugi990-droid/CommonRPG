// SPDX-License-Identifier: MPL-2.0
#include "CharacterPreset.h"

#include "Dom/JsonObject.h"
#include "Misc/FileHelper.h"
#include "Serialization/JsonSerializer.h"

namespace
{
    constexpr int32 SchemaVersion = 1;

    struct FSnapshot
    {
        FCharacterPreset Preset;
        int32 Generation = 0;
        int32 Slot = 0;
    };

    bool ValidPrefix(const FString& Prefix)
    {
        if (Prefix.IsEmpty() || Prefix.Len() > 64) return false;
        for (TCHAR C : Prefix)
            if (!FChar::IsAlnum(C) && C != '_' && C != '-') return false;
        return true;
    }

    FString SlotPath(const FString& Directory, const FString& Prefix, int32 Slot)
    {
        return Directory / FString::Printf(TEXT("%s%d.json"), *Prefix, Slot);
    }

    bool ReadSlot(const FString& Path, const FCharacterSchema& Schema, FSnapshot& Out)
    {
        FString Json;
        TSharedPtr<FJsonObject> Root;
        if (IFileManager::Get().FileSize(*Path) > 65536 ||
            !FFileHelper::LoadFileToString(Json, *Path) ||
            !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) || !Root.IsValid())
        {
            return false;
        }
        double Version, Generation;
        FString Id, Outfit, Palette;
        const TSharedPtr<FJsonObject>* Parameters;
        if (!Root->TryGetNumberField(TEXT("version"), Version) || Version != SchemaVersion ||
            !Root->TryGetNumberField(TEXT("generation"), Generation) ||
            !(Generation >= 1 && Generation < MAX_int32) || Generation != int32(Generation) ||
            !Root->TryGetStringField(TEXT("id"), Id) || !FGuid::Parse(Id, Out.Preset.CharacterId) ||
            (Root->HasField(TEXT("outfit")) && (!Root->TryGetStringField(TEXT("outfit"), Outfit) || Outfit.Len() > 64)) ||
            (Root->HasField(TEXT("palette")) && (!Root->TryGetStringField(TEXT("palette"), Palette) || Palette.Len() > 64)) ||
            !Root->TryGetObjectField(TEXT("parameters"), Parameters))
        {
            return false;
        }
        Out.Preset.Outfit = FName(*Outfit);
        Out.Preset.Palette = FName(*Palette);
        Out.Preset.Values.Reset();
        for (const auto& Entry : (*Parameters)->Values)
        {
            double Value;
            if (Entry.Key.Len() > 128 || !Entry.Value->TryGetNumber(Value) || !FMath::IsFinite(float(Value)))
            {
                return false;
            }
            Out.Preset.Values.Add(FName(*Entry.Key), float(Value));
        }
        Out.Generation = int32(Generation);
        return Out.Preset.Migrate(Schema, true);
    }

    // Alternate slots so an interrupted write always leaves the newest valid copy intact.
    FSnapshot Latest(const FString& Directory, const FCharacterSchema& Schema, const FString& Prefix)
    {
        FSnapshot Best;
        for (int32 Slot = 0; Slot < 2; ++Slot)
        {
            FSnapshot Candidate;
            if (ReadSlot(SlotPath(Directory, Prefix, Slot), Schema, Candidate) && Candidate.Generation > Best.Generation)
            {
                Best = MoveTemp(Candidate);
                Best.Slot = Slot;
            }
        }
        return Best;
    }
}

float FCharacterParameter::Normalize(float Value) const
{
    return (Value - Minimum) / (Maximum - Minimum);
}

bool FCharacterSchema::IsValid() const
{
    if (!FMath::IsFinite(Adapter.PalmOffsetCm) || Adapter.PalmOffsetCm < 0.f) return false;
    TSet<FName> Seen;
    bool HasScale = false;
    for (const auto& Def : Parameters)
    {
        if (Def.Id.IsNone() || Seen.Contains(Def.Id) || Def.Id.ToString().Len() > 128 ||
            !FMath::IsFinite(Def.Minimum) || !FMath::IsFinite(Def.Maximum) || Def.Minimum >= Def.Maximum ||
            !FMath::IsWithinInclusive(Def.Initial, Def.Minimum, Def.Maximum))
        {
            return false;
        }
        Seen.Add(Def.Id);
        if (Def.Mapping == ECharacterMapping::Scale)
        {
            if (HasScale || Def.Minimum <= 0 || !FMath::IsFinite(Def.ScaleReference) || Def.ScaleReference < 0) return false;
            HasScale = true;
        }
        else if (Def.Target.IsNone()) return false;
        if (Def.Mapping == ECharacterMapping::BoneLength &&
            (Def.Minimum <= 0 || (Def.Target != "ArmLength" && Def.Target != "LegLength"))) return false;
    }
    for (const auto* Ids : {&Outfits, &Palettes})
    {
        Seen.Reset();
        for (FName Id : *Ids)
        {
            if (Id.IsNone() || Seen.Contains(Id) || Id.ToString().Len() > 64) return false;
            Seen.Add(Id);
        }
    }
    return true;
}

FCharacterPreset FCharacterPreset::Defaults(const FCharacterSchema& Schema)
{
    FCharacterPreset Result;
    if (!Schema.Outfits.IsEmpty()) Result.Outfit = Schema.Outfits[0];
    if (!Schema.Palettes.IsEmpty()) Result.Palette = Schema.Palettes[0];
    for (const auto& Def : Schema.Parameters)
    {
        Result.Values.Add(Def.Id, Def.Initial);
    }
    return Result;
}

bool FCharacterPreset::Valid(const FCharacterSchema& Schema) const
{
    if (!Schema.IsValid() || !CharacterId.IsValid() ||
        (Schema.Outfits.IsEmpty() ? !Outfit.IsNone() : !Schema.Outfits.Contains(Outfit)) ||
        (Schema.Palettes.IsEmpty() ? !Palette.IsNone() : !Schema.Palettes.Contains(Palette))) return false;
    // Inactive controls survive migration, but only the active rig defines the range.
    const auto* Arm = Schema.Parameters.FindByPredicate([](const FCharacterParameter& Def)
    {
        return Def.Mapping == ECharacterMapping::BoneLength && Def.Target == "ArmLength";
    });
    for (const auto& Entry : Values)
    {
        if (Arm && (Entry.Key == ArmKey(ECharacterBodySide::Left) || Entry.Key == ArmKey(ECharacterBodySide::Right)) &&
            !FMath::IsWithinInclusive(Entry.Value, Arm->Minimum, Arm->Maximum)) return false;
        if (!FMath::IsFinite(Entry.Value) || Entry.Key.ToString().Len() > 128) return false;
    }
    for (const auto& Def : Schema.Parameters)
    {
        const float* Value = Values.Find(Def.Id);
        if (!Value || !FMath::IsWithinInclusive(*Value, Def.Minimum, Def.Maximum)) return false;
    }
    return true;
}

bool FCharacterPreset::Migrate(const FCharacterSchema& Schema, bool FromSave)
{
    // Keep inactive controls intact. Never repair a corrupt mandatory v1 value.
    for (const auto& Def : Schema.Parameters)
    {
        if (!Values.Contains(Def.Id) && (!FromSave || !Def.bRequiredInV1))
            Values.Add(Def.Id, Def.Initial);
    }
    auto Resolve = [](const TCHAR* Kind, const TArray<FName>& Options, FName& Id)
    {
        if (Options.Contains(Id) || (Options.IsEmpty() && Id.IsNone())) return;
        const FName Fallback = Options.IsEmpty() ? NAME_None : Options[0];
        UE_LOG(LogTemp, Warning, TEXT("Character preset: missing %s '%s', using '%s'"),
            Kind, *Id.ToString(), *Fallback.ToString());
        Id = Fallback;
    };
    Resolve(TEXT("outfit"), Schema.Outfits, Outfit);
    Resolve(TEXT("palette"), Schema.Palettes, Palette);
    return Valid(Schema);
}

float FCharacterPreset::ArmRatio(const FCharacterSchema& Schema) const
{
    // A value carried through a model without this control is storage only.
    for (const auto& Def : Schema.Parameters)
        if (Def.Mapping == ECharacterMapping::BoneLength && Def.Target == "ArmLength")
            return Values.FindRef(Def.Id, 100.f) / 100.f;
    return 1.f;
}

FName FCharacterPreset::ArmKey(ECharacterBodySide Side)
{
    return Side == ECharacterBodySide::Left ? TEXT("body.arm_length_l") : TEXT("body.arm_length_r");
}

void FCharacterPreset::LinkArms()
{
    Values.Remove(ArmKey(ECharacterBodySide::Left));
    Values.Remove(ArmKey(ECharacterBodySide::Right));
}

float FCharacterPreset::ArmRatio(const FCharacterSchema& Schema, ECharacterBodySide Side) const
{
    for (const auto& Def : Schema.Parameters)
        if (Def.Mapping == ECharacterMapping::BoneLength && Def.Target == "ArmLength")
            return Values.FindRef(ArmKey(Side), Values.FindRef(Def.Id, 100.f)) / 100.f;
    return 1.f;
}

float FCharacterPreset::Scale(const FCharacterSchema& Schema) const
{
    for (const auto& Def : Schema.Parameters)
    {
        if (Def.Mapping == ECharacterMapping::Scale)
        {
            if (const float* Value = Values.Find(Def.Id))
            {
                return *Value / (Def.ScaleReference > 0 ? Def.ScaleReference : Def.Initial);
            }
        }
    }
    return 1.f;
}

bool FCharacterPreset::Save(const FString& Directory, const FCharacterSchema& Schema, const FString& Prefix) const
{
    if (!ValidPrefix(Prefix) || !Valid(Schema) || !IFileManager::Get().MakeDirectory(*Directory, true))
    {
        return false;
    }
    const FSnapshot Previous = Latest(Directory, Schema, Prefix);
    const FString Path = SlotPath(Directory, Prefix, 1 - Previous.Slot);
    const TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
    Root->SetNumberField(TEXT("version"), SchemaVersion);
    Root->SetNumberField(TEXT("generation"), Previous.Generation + 1);
    Root->SetStringField(TEXT("id"), CharacterId.ToString());
    Root->SetStringField(TEXT("outfit"), Outfit.ToString());
    Root->SetStringField(TEXT("palette"), Palette.ToString());
    const TSharedRef<FJsonObject> Fields = MakeShared<FJsonObject>();
    for (const auto& Entry : Values)
    {
        Fields->SetNumberField(Entry.Key.ToString(), Entry.Value);
    }
    Root->SetObjectField(TEXT("parameters"), Fields);
    FString Json;
    FSnapshot Check;
    return FJsonSerializer::Serialize(Root, TJsonWriterFactory<>::Create(&Json)) &&
        FFileHelper::SaveStringToFile(Json, *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM) &&
        ReadSlot(Path, Schema, Check) && Check.Generation == Previous.Generation + 1;
}

bool FCharacterPreset::Load(const FString& Directory, const FCharacterSchema& Schema, FCharacterPreset& Result, const FString& Prefix)
{
    if (!ValidPrefix(Prefix)) return false;
    FSnapshot Snapshot = Latest(Directory, Schema, Prefix);
    if (Snapshot.Generation == 0)
    {
        return false;
    }
    Result = MoveTemp(Snapshot.Preset);
    return true;
}

bool ApplyProposalSafely(FCharacterPreset& Target, const FCharacterSchema& Schema,
    const FCharacterPresetProposal& Proposal)
{
    if (!Target.Valid(Schema)) return false;
    FCharacterPreset Candidate = Target;
    bool Accepted = false;
    for (const auto& Def : Schema.Parameters)
    {
        const float* Value = Proposal.ProposedValues.Find(Def.Id);
        if (!Value || !FMath::IsFinite(*Value)) continue;
        const float Low = FMath::CeilToFloat(Def.Minimum), High = FMath::FloorToFloat(Def.Maximum);
        if (Low > High) continue;
        Candidate.Values[Def.Id] = FMath::RoundToFloat(FMath::Clamp(*Value, Low, High));
        if (Def.Mapping == ECharacterMapping::BoneLength && Def.Target == "ArmLength") Candidate.LinkArms();
        Accepted = true;
    }
    if (!Accepted || !Candidate.Valid(Schema)) return false;
    Target = MoveTemp(Candidate);
    return true;
}

bool FCharacterProposalPreview::Preview(FCharacterPreset& Target, const FCharacterSchema& Schema,
    const FCharacterPresetProposal& Proposal)
{
    // Trying several alternatives is one edit. Never stack one partial proposal on another.
    FCharacterPreset Candidate = BeforeAiProposal.IsSet() ? BeforeAiProposal.GetValue() : Target;
    if (!ApplyProposalSafely(Candidate, Schema, Proposal)) return false;
    if (!Active()) BeforeAiProposal = Target;
    Target = MoveTemp(Candidate);
    return true;
}

bool FCharacterProposalPreview::Undo(FCharacterPreset& Target)
{
    if (!Active()) return false;
    Target = MoveTemp(BeforeAiProposal.GetValue());
    Confirm();
    return true;
}
