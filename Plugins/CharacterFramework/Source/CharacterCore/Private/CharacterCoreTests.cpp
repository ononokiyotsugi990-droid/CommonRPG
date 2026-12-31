// SPDX-License-Identifier: MPL-2.0
#if WITH_DEV_AUTOMATION_TESTS

#include "CharacterModPack.h"
#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonSerializer.h"

namespace CharacterCoreTests
{
    constexpr auto Flags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;
    const FName Height("body.height_cm");
    const FName Arms("body.arm_length");

    FCharacterSchema MakeSchema()
    {
        FCharacterSchema Schema;
        Schema.Outfits = {"Coat"};
        Schema.Palettes = {"Blue"};
        auto& Stature = Schema.Parameters.AddDefaulted_GetRef();
        Stature.Id = Height;
        Stature.Mapping = ECharacterMapping::Scale;
        Stature.Minimum = 160;
        Stature.Maximum = 200;
        Stature.Initial = 180;
        Stature.bRequiredInV1 = true;

        auto& Length = Schema.Parameters.AddDefaulted_GetRef();
        Length.Id = Arms;
        Length.Mapping = ECharacterMapping::BoneLength;
        Length.Target = "ArmLength";
        Length.Minimum = 80;
        Length.Maximum = 120;
        Length.Initial = 100;
        return Schema;
    }

    struct FTestDirectory
    {
        const FString Root = FPaths::ProjectSavedDir() / TEXT("CommonRPGTests");
        const bool bExistingRoot = IFileManager::Get().DirectoryExists(*Root);
        const FString Path = Root / FGuid::NewGuid().ToString();

        ~FTestDirectory()
        {
            IFileManager::Get().DeleteDirectory(*Path, false, true);
            if (!bExistingRoot) IFileManager::Get().DeleteDirectory(*Root, false, false);
        }
    };

    IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPresetSchemaAndMigration,
        "CommonRPG.CharacterCore.PresetSchemaAndMigration", Flags)

    bool FPresetSchemaAndMigration::RunTest(const FString&)
    {
        const auto Schema = MakeSchema();
        auto Preset = FCharacterPreset::Defaults(Schema);
        if (!TestTrue(TEXT("Valid defaults"), Preset.Valid(Schema))) return false;
        TestEqual(TEXT("Initial height"), Preset.Values.FindRef(Height), 180.f);
        TestEqual(TEXT("Initial arm ratio"), Preset.ArmRatio(Schema), 1.f);
        TestTrue(TEXT("First options"), Preset.Outfit == "Coat" && Preset.Palette == "Blue");

        FCharacterPresetProposal Proposal;
        Proposal.ProposedValues.Add(Height, 250);
        Proposal.ProposedValues.Add(Arms, 50);
        TestTrue(TEXT("Apply bounded proposal"), ApplyProposalSafely(Preset, Schema, Proposal));
        TestEqual(TEXT("Upper limit"), Preset.Values.FindRef(Height), 200.f);
        TestEqual(TEXT("Lower limit"), Preset.Values.FindRef(Arms), 80.f);

        auto Other = Schema;
        Other.Parameters.Pop();
        auto& Build = Other.Parameters.AddDefaulted_GetRef();
        Build.Id = "body.build";
        Build.Target = "Build";
        Build.Initial = 25;
        TestTrue(TEXT("Migrate to another model"), Preset.Migrate(Other, true));
        TestEqual(TEXT("New optional control"), Preset.Values.FindRef(Build.Id), 25.f);
        TestEqual(TEXT("Ignore inactive arms"), Preset.ArmRatio(Other), 1.f);
        TestTrue(TEXT("Return to original model"), Preset.Migrate(Schema, true));
        TestEqual(TEXT("Restore previous proportion"), Preset.ArmRatio(Schema), .8f);
        Preset.Values.Remove(Height);
        TestFalse(TEXT("Reject save missing mandatory height"), Preset.Migrate(Schema, true));
        return true;
    }

    IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDualSlotSaveRotation,
        "CommonRPG.CharacterCore.DualSlotSaveRotation", Flags)

    bool FDualSlotSaveRotation::RunTest(const FString&)
    {
        const FTestDirectory Dir;
        const auto Schema = MakeSchema();
        auto Preset = FCharacterPreset::Defaults(Schema);
        const FString Prefix = TEXT("Preset");
        const FString Slot0 = Dir.Path / TEXT("Preset0.json");
        const FString Slot1 = Dir.Path / TEXT("Preset1.json");
        auto Save = [&](float Value)
        {
            Preset.Values.Add(Height, Value);
            return Preset.Save(Dir.Path, Schema, Prefix);
        };
        auto Loads = [&](float Expected)
        {
            FCharacterPreset Loaded;
            return FCharacterPreset::Load(Dir.Path, Schema, Loaded, Prefix) &&
                Loaded.CharacterId == Preset.CharacterId && Loaded.Values.FindRef(Height) == Expected;
        };
        auto CheckSlot = [&](const FString& Path, int32 Generation, float Expected)
        {
            FString Json;
            TSharedPtr<FJsonObject> Root;
            const TSharedPtr<FJsonObject>* Fields = nullptr;
            int32 Version, Serial;
            double SavedHeight, SavedArms;
            FString Id, Outfit, Palette;
            return FFileHelper::LoadFileToString(Json, *Path) &&
                FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) && Root &&
                Root->Values.Num() == 6 &&
                Root->TryGetNumberField(TEXT("version"), Version) && Version == 1 &&
                Root->TryGetNumberField(TEXT("generation"), Serial) && Serial == Generation &&
                Root->TryGetStringField(TEXT("id"), Id) && Id == Preset.CharacterId.ToString() &&
                Root->TryGetStringField(TEXT("outfit"), Outfit) && Outfit == Preset.Outfit.ToString() &&
                Root->TryGetStringField(TEXT("palette"), Palette) && Palette == Preset.Palette.ToString() &&
                Root->TryGetObjectField(TEXT("parameters"), Fields) && (*Fields)->Values.Num() == 2 &&
                (*Fields)->TryGetNumberField(Height.ToString(), SavedHeight) && SavedHeight == Expected &&
                (*Fields)->TryGetNumberField(Arms.ToString(), SavedArms) && SavedArms == 100;
        };

        TestTrue(TEXT("First generation in slot 1"), Save(170) && CheckSlot(Slot1, 1, 170));
        TestTrue(TEXT("Second generation in slot 0"), Save(180) && CheckSlot(Slot0, 2, 180));
        TestTrue(TEXT("Prefer slot 0 over older slot 1"), Loads(180));
        TestTrue(TEXT("Rotate with only source fields"), Save(190) && CheckSlot(Slot1, 3, 190));
        TestTrue(TEXT("Prefer slot 1 over older slot 0"), Loads(190));
        TestTrue(TEXT("Remove newest slot"), IFileManager::Get().Delete(*Slot1, true));
        TestTrue(TEXT("Recover from missing slot"), Loads(180));
        TestTrue(TEXT("Recreate missing slot"), Save(195) && CheckSlot(Slot1, 3, 195));
        TestTrue(TEXT("Truncate newest slot"), FFileHelper::SaveStringToFile(TEXT("{"), *Slot1));
        TestTrue(TEXT("Recover from corrupt slot"), Loads(180));
        TestTrue(TEXT("Remove last valid slot"), IFileManager::Get().Delete(*Slot0, true));
        FCharacterPreset Loaded;
        TestFalse(TEXT("No valid generation"), FCharacterPreset::Load(Dir.Path, Schema, Loaded, Prefix));
        return true;
    }

    IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDerivedStatsAndCapabilities,
        "CommonRPG.CharacterCore.DerivedStatsAndCapabilities", Flags)

    bool FDerivedStatsAndCapabilities::RunTest(const FString&)
    {
        const auto Schema = MakeSchema();
        auto Preset = FCharacterPreset::Defaults(Schema);
        const auto Left = ECharacterBodySide::Left;
        const auto Right = ECharacterBodySide::Right;
        Preset.Values.Add(Height, 198);
        Preset.Values.Add(FCharacterPreset::ArmKey(Right), 120);
        TestEqual(TEXT("Height scale"), Preset.Scale(Schema), 1.1f);
        TestEqual(TEXT("Left retains shared ratio"), Preset.ArmRatio(Schema, Left), 1.f);
        Preset.Values.Add(FCharacterPreset::ArmKey(Left), 90);
        TestEqual(TEXT("Right unchanged"), Preset.ArmRatio(Schema, Right), 1.2f);
        TestEqual(TEXT("Independent left ratio"), Preset.ArmRatio(Schema, Left), .9f);

        const auto Base = FCharacterDerivedStats::Evaluate(Preset, Schema);
        TestEqual(TEXT("Tall presence"), Base.Presence, 70.7f);
        TestEqual(TEXT("Longer arm wins"), Base.LongestArmRatio, 1.2f);
        TestEqual(TEXT("Asymmetry penalty"), Base.BalanceScore, 79.f);
        FCharacterAugmentSpec Brace{};
        Brace.Slot = ECharacterAugmentSlot::Legs;
        Brace.LegSupportBonus = 25;
        Brace.AgilityDelta = 5;
        auto Equipped = Base;
        Brace.Apply(Equipped);
        TestEqual(TEXT("Brace support"), Equipped.LegSupport, 75.f);
        TestEqual(TEXT("Supported lift"), Equipped.SingleHandLiftKg, 11.2f);
        TestEqual(TEXT("Agility bonus"), Equipped.Agility, Base.Agility + 5);
        TestTrue(TEXT("Innate stats unchanged"), FCharacterDerivedStats::Evaluate(Preset, Schema) == Base);
        Preset.LinkArms();
        TestEqual(TEXT("Left relinked"), Preset.ArmRatio(Schema, Left), 1.f);
        TestEqual(TEXT("Right relinked"), Preset.ArmRatio(Schema, Right), 1.f);
        return true;
    }

    IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTraitsAndReputation,
        "CommonRPG.CharacterCore.TraitsAndReputation", Flags)

    bool FTraitsAndReputation::RunTest(const FString&)
    {
        const auto Schema = MakeSchema();
        auto Preset = FCharacterPreset::Defaults(Schema);
        const auto Neutral = FCharacterTraitProfile::Describe(FCharacterDerivedStats::Evaluate(Preset, Schema), false);
        TestTrue(TEXT("Symmetric baseline"), Neutral.Has("Balanced") && !Neutral.Has("LongArm"));
        Preset.Values.Add(FCharacterPreset::ArmKey(ECharacterBodySide::Left), 120);
        const auto Traits = FCharacterTraitProfile::Describe(FCharacterDerivedStats::Evaluate(Preset, Schema), true);
        TestTrue(TEXT("Extended arm and complete look"), Traits.Has("LongArm") && Traits.Has("Complete"));
        TestFalse(TEXT("Asymmetric proportions"), Traits.Has("Balanced"));

        FCharacterReputationState Rep;
        Rep.Change("Guild", 25);
        TestEqual(TEXT("Normal gain"), Rep.Get("Guild"), 25);
        Rep.Change("Guild", MAX_int32);
        TestEqual(TEXT("Upper clamp"), Rep.Get("Guild"), 100);
        Rep.Change("Guild", -250);
        TestEqual(TEXT("Lower clamp"), Rep.Get("Guild"), -100);
        Rep.Change("Guild", 1);
        TestEqual(TEXT("Recover from floor"), Rep.Get("Guild"), -99);
        TestEqual(TEXT("Independent faction"), Rep.Get("Town"), 0);
        return true;
    }

    IMPLEMENT_SIMPLE_AUTOMATION_TEST(FModPackValidation,
        "CommonRPG.CharacterCore.ModPackValidation", Flags)

    bool FModPackValidation::RunTest(const FString&)
    {
        const FTestDirectory Dir;
        const FString Import = Dir.Path / TEXT("Import");
        if (!TestTrue(TEXT("Create import directory"), IFileManager::Get().MakeDirectory(*Import, true))) return false;
        const auto Schema = MakeSchema();
        FCharacterModPack Pack;
        TArray<FString> Diagnostics;
        const FString Valid = TEXT(R"({"augments":[{"Id":"Grip","Name":"Grip","Slot":"RightArm",
            "OutputBonusKg":7,"LegSupportBonus":0,"AgilityDelta":0}],
            "templates":[{"Id":"Tall","Name":"Tall","Values":{"body.height_cm":190}}]})");
        auto Write = [](const FString& Path, const FString& Json)
        {
            return FFileHelper::SaveStringToFile(Json, *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
        };
        const FString Leaf = TEXT("Pack.json");
        if (!TestTrue(TEXT("Write valid pack"), Write(Import / Leaf, Valid)) ||
            !TestTrue(TEXT("Load valid pack"), Pack.Load(Import, Leaf, Schema, Diagnostics))) return false;
        TestTrue(TEXT("No diagnostics"), Diagnostics.IsEmpty());
        TestTrue(TEXT("Parsed proposal"), Pack.Templates.Num() == 1 &&
            Pack.Templates[0].Proposal.ProposedValues.FindRef(Height) == 190);
        if (!TestTrue(TEXT("One unilateral modifier"), Pack.Augments.Num() == 1 &&
            Pack.Augments[0].Modifiers.Num() == 1)) return false;
        const auto& Modifier = Pack.Augments[0].Modifiers[0];
        TestTrue(TEXT("Right only, no left bonus"), Modifier.TargetZone == ECharacterBodyZone::RightArm &&
            Modifier.SourceId == "Grip" && Modifier.bTransient);
        TestEqual(TEXT("Right output bonus"), Modifier.OutputBonusKg, 7.f);

        auto Reject = [&](const FString& File, const TCHAR* Reason)
        {
            Diagnostics.Reset();
            TestFalse(Reason, Pack.Load(Import, File, Schema, Diagnostics));
            TestTrue(TEXT("Specific rejection diagnostic"), !Diagnostics.IsEmpty() && Diagnostics[0].Contains(Reason));
            TestTrue(TEXT("Preserve accepted pack"), Pack.Augments.Num() == 1 && Pack.Augments[0].Id == "Grip" &&
                Pack.Templates.Num() == 1 && Pack.Templates[0].Id == "Tall");
        };
        TestTrue(TEXT("Write out-of-range value"), Write(Import / Leaf, Valid.Replace(TEXT("190"), TEXT("201"))));
        Reject(Leaf, TEXT("invalid fields or parameters"));
        TestTrue(TEXT("Write duplicate key"), Write(Import / Leaf,
            Valid.Replace(TEXT("190"), TEXT("185,\"body.height_cm\":190"))));
        Reject(Leaf, TEXT("duplicate key"));
        TestTrue(TEXT("Valid file outside import root"), Write(Dir.Path / Leaf, Valid));
        Reject(TEXT("../Pack.json"), TEXT("unsafe"));
        return true;
    }
}

#endif // WITH_DEV_AUTOMATION_TESTS
