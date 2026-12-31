// SPDX-License-Identifier: MPL-2.0
#include "CharacterModPack.h"
#include "CharacterLocalFile.h"
#include "Serialization/JsonSerializer.h"

namespace CharacterMod
{
    // Reject malformed UTF-8 instead of accepting replacement characters. Accept an optional BOM.
    bool Decode(const TArray64<uint8>& Bytes, FString& Json)
    {
        const int32 Skip = Bytes.Num() >= 3 && !FMemory::Memcmp(Bytes.GetData(), "\xef\xbb\xbf", 3) ? 3 : 0;
        const auto* Data = reinterpret_cast<const UTF8CHAR*>(Bytes.GetData() + Skip);
        const int32 Size = int32(Bytes.Num()) - Skip;
        if (!Size || memchr(Data, 0, Size)) return false;
        const auto Decoded = StringCast<TCHAR>(Data, Size);
        const auto Encoded = StringCast<UTF8CHAR>(Decoded.Get(), Decoded.Length());
        if (Encoded.Length() != Size || FMemory::Memcmp(Encoded.Get(), Data, Size)) return false;
        Json = FString(Decoded.Length(), Decoded.Get());
        return true;
    }

    // Bound depth before building the DOM. A DOM alone would silently overwrite duplicate keys.
    bool CheckTokens(const FString& Json)
    {
        if (Json.Contains(TEXT("\\u0000"))) return false;
        bool Quoted = false, Escaped = false;
        TCHAR Previous = 0;
        for (TCHAR C : Json)
        {
            if (Quoted && C < 32) return false;
            if (!Quoted && C != ' ' && C != '\r' && C != '\n' && C != '\t')
            {
                // A close immediately after a separator must never stand in for a value.
                if (C < 32 || ((C == ']' || C == '}') && (Previous == ',' || Previous == ':'))) return false;
                Previous = C;
            }
            if (Escaped) Escaped = false;
            else if (C == '\\') Escaped = true;
            else if (C == '"') Quoted = !Quoted;
        }
        auto Reader = TJsonReaderFactory<>::Create(Json);
        struct FContainer
        {
            bool IsObject;
            TSet<FString> Keys;
        };
        TArray<FContainer> Stack;
        EJsonNotation Token;
        int32 Count = 0;
        while (Reader->ReadNext(Token))
        {
            if (++Count > 4096 || Token == EJsonNotation::Error) return false;
            const FString& Key = Reader->GetIdentifier();
            if (Token == EJsonNotation::ObjectEnd || Token == EJsonNotation::ArrayEnd)
            {
                if (Stack.IsEmpty() || !Key.IsEmpty() ||
                    Stack.Last().IsObject != (Token == EJsonNotation::ObjectEnd)) return false;
                Stack.Pop();
                continue;
            }
            if (Stack.IsEmpty() && Token != EJsonNotation::ObjectStart) return false;
            if (!Stack.IsEmpty() && Stack.Last().IsObject)
            {
                if (Key.IsEmpty() || Key.Len() > 128) return false;
                const FString Lower = Key.ToLower();
                if (Stack.Last().Keys.Contains(Lower)) return false;
                Stack.Last().Keys.Add(Lower);
            }
            if (Token == EJsonNotation::ObjectStart || Token == EJsonNotation::ArrayStart)
            {
                if (Stack.Num() >= 4) return false;
                Stack.Add(FContainer{Token == EJsonNotation::ObjectStart, {}});
            }
        }
        return Stack.IsEmpty() && Reader->GetErrorMessage().IsEmpty();
    }

    bool ValidId(const FString& Id)
    {
        if (Id.IsEmpty() || Id.Len() > 48 || Id == TEXT("None") || Id.Contains(TEXT("..")) ||
            Id.EndsWith(TEXT(".")) || Id[0] > 127 || !FChar::IsAlpha(Id[0])) return false;
        for (TCHAR C : Id)
            if (C > 127 || (!FChar::IsAlnum(C) && C != '.' && C != '_' && C != '-')) return false;
        return true;
    }

    bool ReadString(const FJsonObject& Obj, const TCHAR* Key, FString& Value)
    {
        return Obj.HasTypedField<EJson::String>(Key) && Obj.TryGetStringField(Key, Value);
    }

    bool ReadNumber(const FJsonObject& Obj, const TCHAR* Key, double Low, double High, double& Value)
    {
        return Obj.HasTypedField<EJson::Number>(Key) && Obj.TryGetNumberField(Key, Value) &&
            FMath::IsFinite(Value) && Value >= Low && Value <= High;
    }

    bool ReadAugment(const FJsonObject& Obj, FCharacterAugmentSpec& Item)
    {
        FString Slot;
        double Output, Support, Agility;
        if (Obj.Values.Num() != 6 || !ReadString(Obj, TEXT("Slot"), Slot) ||
            !ReadNumber(Obj, TEXT("OutputBonusKg"), -20, 40, Output) ||
            !ReadNumber(Obj, TEXT("LegSupportBonus"), 0, 80, Support) ||
            !ReadNumber(Obj, TEXT("AgilityDelta"), -30, 30, Agility)) return false;
        if (Slot == TEXT("Legs"))
        {
            if (Output != 0) return false;
            Item.Slot = ECharacterAugmentSlot::Legs;
        }
        else
        {
            if (Support != 0 || (Slot != TEXT("RightArm") && Slot != TEXT("BothArms"))) return false;
            Item.Slot = Slot == TEXT("BothArms") ? ECharacterAugmentSlot::BothArms : ECharacterAugmentSlot::RightArm;
            if (Item.Slot == ECharacterAugmentSlot::BothArms)
                Item.Modifiers.Add({Item.Id, ECharacterBodyZone::LeftArm, float(Output)});
            Item.Modifiers.Add({Item.Id, ECharacterBodyZone::RightArm, float(Output)});
        }
        Item.LegSupportBonus = float(Support);
        Item.AgilityDelta = float(Agility);
        return true;
    }

    bool ReadNpc(const FJsonObject& Obj, FNpcPreferenceProfile& Npc)
    {
        FString Faction;
        double Favor, Wary;
        const TSharedPtr<FJsonObject>* Weights;
        if (Obj.Values.Num() != 6 || !ReadString(Obj, TEXT("FactionId"), Faction) || !ValidId(Faction) ||
            !ReadNumber(Obj, TEXT("FavorAt"), 1, 100, Favor) || Favor != int32(Favor) ||
            !ReadNumber(Obj, TEXT("WaryAt"), -100, -1, Wary) || Wary != int32(Wary) ||
            !Obj.TryGetObjectField(TEXT("Weights"), Weights) || (*Weights)->Values.IsEmpty() ||
            (*Weights)->Values.Num() > 32) return false;
        Npc.FactionId = FName(*Faction);
        Npc.FavorAt = int32(Favor);
        Npc.WaryAt = int32(Wary);
        for (const auto& Pair : (*Weights)->Values)
        {
            double Weight = 0;
            if (!ValidId(FString(*Pair.Key)) || !ReadNumber(**Weights, *Pair.Key, MIN_int32, MAX_int32, Weight) ||
                Weight != int32(Weight)) return false;
            Npc.Weights.Add(FName(*Pair.Key), FMath::Clamp(int32(Weight), -20, 20));
        }
        return true;
    }

    bool ReadTemplate(const FJsonObject& Obj, const FCharacterSchema& Schema, FCharacterPresetProposal& Proposal)
    {
        const TSharedPtr<FJsonObject>* Values;
        if (Obj.Values.Num() != 3 || !Obj.TryGetObjectField(TEXT("Values"), Values)) return false;
        for (const auto& Pair : (*Values)->Values)
        {
            const FString Param(*Pair.Key);
            const auto* Def = Schema.Parameters.FindByPredicate([&](const auto& P) {
                return P.Id.ToString().Equals(Param, ESearchCase::IgnoreCase);
            });
            double Value;
            if (!Def || !ReadNumber(**Values, *Pair.Key, Def->Minimum, Def->Maximum, Value)) return false;
            Proposal.ProposedValues.Add(Def->Id, float(Value));
        }
        auto Scratch = FCharacterPreset::Defaults(Schema);
        if (!ApplyProposalSafely(Scratch, Schema, Proposal)) return false;
        for (auto& Pair : Proposal.ProposedValues) Pair.Value = Scratch.Values[Pair.Key];
        return true;
    }
}

bool FCharacterModPack::Load(const FString& Directory, const FString& Leaf, const FCharacterSchema& Schema,
    TArray<FString>& Diagnostics)
{
    using namespace CharacterMod;
    auto Reject = [&](const FString& Reason)
    {
        Diagnostics.Add(Leaf.Left(120) + TEXT(": ") + Reason);
        return false;
    };
    TArray64<uint8> Bytes;
    FString Json;
    TSharedPtr<FJsonObject> Root;
    if (!Leaf.EndsWith(TEXT(".json"), ESearchCase::IgnoreCase) ||
        !ReadCharacterLocalFile(Directory, Leaf, 256 * 1024, Bytes))
        return Reject(TEXT("unsafe, unreadable, empty or oversized file"));
    if (!Decode(Bytes, Json)) return Reject(TEXT("invalid UTF-8"));
    if (!CheckTokens(Json) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) || !Root)
        return Reject(TEXT("invalid JSON, duplicate key or excessive complexity"));
    if (!Schema.IsValid()) return Reject(TEXT("invalid character schema"));

    FCharacterModPack Candidate;
    TSet<FName> Ids;
    for (const auto& Section : Root->Values)
    {
        const FString Key(*Section.Key);
        const TArray<TSharedPtr<FJsonValue>>* Rows;
        if ((Key != TEXT("augments") && Key != TEXT("npcs") && Key != TEXT("templates")) ||
            !Root->TryGetArrayField(Key, Rows) || Rows->Num() > 32)
            return Reject(TEXT("unknown section or invalid array (max 32)"));
        for (int32 I = 0; I < Rows->Num(); ++I)
        {
            const FString At = FString::Printf(TEXT("%s[%d] "), *Key, I);
            const TSharedPtr<FJsonObject>* Row;
            if (!(*Rows)[I]->TryGetObject(Row)) return Reject(At + TEXT("object required"));
            const auto& Obj = **Row;
            FString Id, Name;
            if (!ReadString(Obj, TEXT("Id"), Id) || !ValidId(Id) || Ids.Contains(FName(*Id)))
                return Reject(At + TEXT("missing, invalid or duplicate Id"));
            if (!ReadString(Obj, TEXT("Name"), Name) || Name.Len() > 48 || Name.TrimStartAndEnd().IsEmpty())
                return Reject(At + TEXT("invalid Name"));
            for (TCHAR C : Name)
                if (C < 32 || C == 127 || (C >= 0x2028 && C <= 0x202e) || (C >= 0xd800 && C <= 0xdfff))
                    return Reject(At + TEXT("unsupported Name character"));
            const FName ItemId(*Id);
            Ids.Add(ItemId);
            if (Key == TEXT("augments"))
            {
                auto& Item = Candidate.Augments.AddDefaulted_GetRef();
                Item.Id = ItemId;
                Item.DisplayName = Name;
                if (!ReadAugment(Obj, Item)) return Reject(At + TEXT("invalid fields, slot or bonus range"));
            }
            else if (Key == TEXT("npcs"))
            {
                auto& Npc = Candidate.Npcs.AddDefaulted_GetRef();
                Npc.Id = ItemId;
                Npc.Name = Name;
                if (!ReadNpc(Obj, Npc)) return Reject(At + TEXT("invalid fields, faction, thresholds or weights"));
            }
            else
            {
                auto& Style = Candidate.Templates.AddDefaulted_GetRef();
                Style.Id = ItemId;
                Style.Proposal.Rationale = Name;
                if (!ReadTemplate(Obj, Schema, Style.Proposal)) return Reject(At + TEXT("invalid fields or parameters"));
            }
        }
    }
    if (Ids.IsEmpty()) return Reject(TEXT("empty pack"));
    *this = MoveTemp(Candidate);
    return true;
}
