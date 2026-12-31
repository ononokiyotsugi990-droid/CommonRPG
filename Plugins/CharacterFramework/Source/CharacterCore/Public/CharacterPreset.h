// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "CoreMinimal.h"
#include "CharacterPreset.generated.h"

UENUM(BlueprintType)
enum class ECharacterMapping : uint8
{
    Scale, Morph, Color, BoneLength
};

USTRUCT(BlueprintType)
struct CHARACTERCORE_API FCharacterParameter
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere) FName Id;
    UPROPERTY(EditAnywhere) FString Label;
    UPROPERTY(EditAnywhere) FString Category;
    UPROPERTY(EditAnywhere) FString Unit;
    UPROPERTY(EditAnywhere) float Minimum = 0;
    UPROPERTY(EditAnywhere) float Maximum = 100;
    UPROPERTY(EditAnywhere) float Initial = 0;
    // Bind-space size. Zero keeps the legacy convention of using Initial.
    UPROPERTY(EditAnywhere, meta=(ClampMin="0")) float ScaleReference = 0;
    UPROPERTY(EditAnywhere) ECharacterMapping Mapping = ECharacterMapping::Morph;
    // Morph, vector material parameter, or ArmLength / LegLength (percent).
    UPROPERTY(EditAnywhere) FName Target;
    UPROPERTY(EditAnywhere) FName Slot;
    UPROPERTY(EditAnywhere) FLinearColor Low = FLinearColor::Black;
    UPROPERTY(EditAnywhere) FLinearColor High = FLinearColor::White;
    UPROPERTY(EditAnywhere) bool bRequiredInV1 = false;

    float Normalize(float Value) const;
};

enum class ECharacterBodySide : uint8 { Left, Right };

USTRUCT(BlueprintType)
struct CHARACTERCORE_API FCharacterLegChain
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere) FName Thigh;
    UPROPERTY(EditAnywhere) FName Calf;
    UPROPERTY(EditAnywhere) FName Foot;
};

// Names are authored per definition. Defaults also apply to pre-adapter assets.
USTRUCT(BlueprintType)
struct CHARACTERCORE_API FCharacterArmChain
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere) FName Upper;
    UPROPERTY(EditAnywhere) FName Lower;
    UPROPERTY(EditAnywhere) FName Hand;
};

USTRUCT(BlueprintType)
struct CHARACTERCORE_API FCharacterModelAdapter
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere) FCharacterArmChain Left = { "upperarm_l", "lowerarm_l", "hand_l" };
    UPROPERTY(EditAnywhere) FCharacterArmChain Right = { "upperarm_r", "lowerarm_r", "hand_r" };
    UPROPERTY(EditAnywhere) FCharacterLegChain LeftLeg = { "thigh_l", "calf_l", "foot_l" };
    UPROPERTY(EditAnywhere) FCharacterLegChain RightLeg = { "thigh_r", "calf_r", "foot_r" };
    UPROPERTY(EditAnywhere, meta=(ClampMin="0")) float PalmOffsetCm = 8.f;
};

struct CHARACTERCORE_API FCharacterSchema
{
    FCharacterModelAdapter Adapter;
    TArray<FCharacterParameter> Parameters;
    TArray<FName> Outfits;
    TArray<FName> Palettes;
    bool IsValid() const;
};

struct CHARACTERCORE_API FCharacterPreset
{
    FGuid CharacterId = FGuid::NewGuid();
    FName Outfit;
    FName Palette;
    TMap<FName, float> Values;

    static FCharacterPreset Defaults(const FCharacterSchema& Schema);
    bool Valid(const FCharacterSchema& Schema) const;
    bool Migrate(const FCharacterSchema& Schema, bool FromSave = false);
    float ArmRatio(const FCharacterSchema& Schema) const;
    static FName ArmKey(ECharacterBodySide Side);
    float ArmRatio(const FCharacterSchema& Schema, ECharacterBodySide Side) const;
    void LinkArms();
    float Scale(const FCharacterSchema& Schema) const;
    bool Save(const FString& Directory, const FCharacterSchema& Schema, const FString& Prefix = TEXT("Studio")) const;
    static bool Load(const FString& Directory, const FCharacterSchema& Schema, FCharacterPreset& Result, const FString& Prefix = TEXT("Studio"));
};

// Game rules are supplied by the host. Only source parameters persist.
class CHARACTERCORE_API ICharacterAttributes
{
public:
    virtual ~ICharacterAttributes() = default;
    virtual float Evaluate(const FCharacterPreset& Preset, const FCharacterSchema& Schema) const = 0;
};

struct CHARACTERCORE_API FCharacterPresetProposal
{
    TMap<FName, float> ProposedValues;
    FString Rationale;
    bool bFromLocalAi = false;
};

CHARACTERCORE_API bool ApplyProposalSafely(FCharacterPreset& Target, const FCharacterSchema& Schema,
    const FCharacterPresetProposal& Proposal);

struct CHARACTERCORE_API FCharacterProposalPreview
{
    bool Preview(FCharacterPreset& Target, const FCharacterSchema& Schema, const FCharacterPresetProposal& Proposal);
    bool Undo(FCharacterPreset& Target);
    bool Active() const { return BeforeAiProposal.IsSet(); }
    void Confirm() { BeforeAiProposal.Reset(); }
private:
    TOptional<FCharacterPreset> BeforeAiProposal;
};
