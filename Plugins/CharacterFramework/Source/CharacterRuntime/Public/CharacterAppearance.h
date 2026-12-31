// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Engine/DataAsset.h"
#include "CharacterPreset.h"
#include "CharacterAppearance.generated.h"

class USkeletalMesh;
class USkeletalMeshComponent;
class UMaterialInterface;

USTRUCT(BlueprintType)
struct CHARACTERRUNTIME_API FCharacterSurface
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere) int32 Index = 0;
    UPROPERTY(EditAnywhere) TObjectPtr<UMaterialInterface> Material;
    UPROPERTY(EditAnywhere) FName Channel;
    UPROPERTY(EditAnywhere) FName Parameter = TEXT("Tint");
    UPROPERTY(EditAnywhere) bool bFaceLighting = false;
};

USTRUCT(BlueprintType)
struct CHARACTERRUNTIME_API FCharacterPart
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere) FName Slot;
    UPROPERTY(EditAnywhere) TObjectPtr<USkeletalMesh> Mesh;
    UPROPERTY(EditAnywhere) TArray<FCharacterSurface> Surfaces;
    UPROPERTY(EditAnywhere) bool bHideInFirstPerson = false;
    UPROPERTY(EditAnywhere) bool bOutline = true;
};

USTRUCT(BlueprintType)
struct CHARACTERRUNTIME_API FCharacterOutfit
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere) FName Id;
    UPROPERTY(EditAnywhere) FString Label;
    UPROPERTY(EditAnywhere) TArray<FCharacterPart> Parts;
};

USTRUCT(BlueprintType)
struct CHARACTERRUNTIME_API FCharacterPalette
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere) FName Id;
    UPROPERTY(EditAnywhere) FString Label;
    UPROPERTY(EditAnywhere) TMap<FName, FLinearColor> Colors;
};

struct FCharacterReferenceArm : FCharacterArmChain
{
    FVector Shoulder = FVector::ZeroVector;
    float Length = 0.f;
};

UCLASS(BlueprintType)
class CHARACTERRUNTIME_API UCharacterDefinition : public UPrimaryDataAsset
{
    GENERATED_BODY()
public:
    UPROPERTY(EditAnywhere) FString DisplayName;
    UPROPERTY(EditAnywhere) FCharacterModelAdapter Adapter;
    UPROPERTY(EditAnywhere) TArray<FCharacterParameter> Parameters;
    UPROPERTY(EditAnywhere) FCharacterPart Body;
    UPROPERTY(EditAnywhere) TArray<FCharacterPart> BaseParts;
    UPROPERTY(EditAnywhere) TArray<FCharacterOutfit> Outfits;
    UPROPERTY(EditAnywhere) TArray<FCharacterPalette> Palettes;
    UPROPERTY(EditAnywhere) FName HeadBone = TEXT("head");
    UPROPERTY(EditAnywhere) bool bIntegratedHead = false;
    UPROPERTY(EditAnywhere) TObjectPtr<UMaterialInterface> OutlineMaterial;

    bool ResolveArms(FCharacterReferenceArm (&Out)[2]) const;
    FCharacterSchema MakeSchema() const;
    const FCharacterPart* ResolveGarment(const FCharacterPart& Requested) const;
};

UCLASS(ClassGroup=(Character), meta=(BlueprintSpawnableComponent))
class CHARACTERRUNTIME_API UCharacterAppearance : public UActorComponent
{
    GENERATED_BODY()
public:
    UPROPERTY(EditAnywhere, Category="Appearance") TObjectPtr<UCharacterDefinition> Definition;

    // Validate the replacement rig before discarding any active components.
    bool ChangeDefinition(UCharacterDefinition* Next, USkeletalMeshComponent* Leader);
    bool InitializeParts(USkeletalMeshComponent* Leader);
    bool ApplyPreset(const FCharacterPreset& Preset);
    USkeletalMeshComponent* Part(FName Slot) const;
    void SetFirstPerson(bool bEnabled);
    void SetOutline(bool bEnabled);
    void SetKeyLightDirection(const FVector& WorldDirection);
    bool IsOutlined() const { return bOutlined; }
    bool HasProportions() const { return PoseHandle.IsValid(); }
    void SetFittingPose(bool bEnabled) { bFittingPose = bEnabled; }
    TFunction<void(const USkeletalMeshComponent&, TArrayView<FTransform>)> FittingPoseOverride;
    float HeightDelta() const { return LegSpan * (LegRatio - 1.f); }
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    const FCharacterSchema& Schema() const { return Registry; }

private:
    UPROPERTY(Transient) TMap<FName, TObjectPtr<USkeletalMeshComponent>> Components;
    UPROPERTY(Transient) TArray<TObjectPtr<UMaterialInstanceDynamic>> FaceMaterials;
    FCharacterSchema Registry;
    TSet<FName> HiddenSlots;
    TSet<FName> OutlineSlots;
    bool bFirstPerson = false;
    bool bOutlined = false;
    bool bFittingPose = false;
    FDelegateHandle PoseHandle;
    float ArmRatioLeft = 1.f, ArmRatioRight = 1.f;
    float LegRatio = 1.f;
    float LegSpan = 0.f;
    struct FLimb
    {
        int32 Upper, Lower, End;
        bool bArm, bLeft;
    };
    TArray<FLimb> Limbs;
    bool PrepareRig(const UCharacterDefinition& Model, TArray<FLimb>& Chains, float& Span) const;
    void ClearParts();
    void BuildParts(USkeletalMeshComponent* Leader);
    void ApplyProportions();
};
