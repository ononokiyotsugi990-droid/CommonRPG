// SPDX-License-Identifier: MPL-2.0
#include "CharacterAppearance.h"

#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInstanceDynamic.h"

bool UCharacterDefinition::ResolveArms(FCharacterReferenceArm (&Out)[2]) const
{
    if (!Body.Mesh || Adapter.Left.Hand == Adapter.Right.Hand) return false;
    const auto& Ref = Body.Mesh->GetRefSkeleton();
    const auto& Pose = Ref.GetRefBonePose();
    for (int32 I : {0, 1})
    {
        const auto& Chain = I ? Adapter.Right : Adapter.Left;
        const int32 U = Ref.FindBoneIndex(Chain.Upper);
        const int32 L = Ref.FindBoneIndex(Chain.Lower);
        const int32 H = Ref.FindBoneIndex(Chain.Hand);
        if (U < 0 || L < 0 || H < 0 || Ref.GetParentIndex(L) != U || Ref.GetParentIndex(H) != L)
            return false;
        FTransform Shoulder = Pose[U];
        for (int32 P = Ref.GetParentIndex(U); P >= 0; P = Ref.GetParentIndex(P)) Shoulder *= Pose[P];
        const FTransform Elbow = Pose[L] * Shoulder;
        const FTransform Wrist = Pose[H] * Elbow;
        const float Length = FVector::Distance(Shoulder.GetLocation(), Elbow.GetLocation()) +
            FVector::Distance(Elbow.GetLocation(), Wrist.GetLocation());
        if (!FMath::IsFinite(Length) || Length <= 0.f) return false;
        Out[I] = {Chain, Shoulder.GetLocation(), Length};
    }
    return true;
}

FCharacterSchema UCharacterDefinition::MakeSchema() const
{
    FCharacterSchema Result;
    Result.Adapter = Adapter;
    Result.Parameters = Parameters;
    // Extend legacy unipolar body morphs without rebasing old zero or positive weights.
    for (auto& P : Result.Parameters)
        if (P.Mapping == ECharacterMapping::Morph && P.Minimum == 0 && P.Initial == 0 && P.Maximum == 100 &&
            (P.Id == "body.build" || P.Id == "body.shoulder_width" || P.Id == "body.arm_thickness" ||
             P.Id == "body.leg_thickness" || P.Id == "body.waist"))
            P.Minimum = -100;
    for (const auto& Outfit : Outfits) Result.Outfits.Add(Outfit.Id);
    for (const auto& Palette : Palettes) Result.Palettes.Add(Palette.Id);
    return Result;
}

const FCharacterPart* UCharacterDefinition::ResolveGarment(const FCharacterPart& Requested) const
{
    if (Requested.Mesh) return &Requested;
    // The first available mesh for this slot is the default; never substitute a different layer.
    for (const auto& Outfit : Outfits)
    {
        for (const auto& Candidate : Outfit.Parts)
        {
            if (Candidate.Slot == Requested.Slot && Candidate.Mesh) return &Candidate;
        }
    }
    return nullptr;
}

USkeletalMeshComponent* UCharacterAppearance::Part(FName Slot) const
{
    return Components.FindRef(Slot);
}

bool UCharacterAppearance::PrepareRig(const UCharacterDefinition& Model, TArray<FLimb>& Chains, float& Span) const
{
    if (!Model.Body.Mesh || Model.Body.Slot.IsNone() || !Model.MakeSchema().IsValid()) return false;
    auto HasLength = [&](FName Target)
    {
        return Model.Parameters.ContainsByPredicate([Target](const auto& P)
        {
            return P.Mapping == ECharacterMapping::BoneLength && P.Target == Target;
        });
    };
    const bool HasArms = HasLength("ArmLength");
    const bool HasLegs = HasLength("LegLength");
    if (HasArms || HasLegs)
    {
        const auto& Ref = Model.Body.Mesh->GetRefSkeleton();
        for (bool Left : {true, false})
        {
            const auto& Arm = Left ? Model.Adapter.Left : Model.Adapter.Right;
            const auto& Leg = Left ? Model.Adapter.LeftLeg : Model.Adapter.RightLeg;
            if (HasArms)
                Chains.Add({Ref.FindBoneIndex(Arm.Upper), Ref.FindBoneIndex(Arm.Lower), Ref.FindBoneIndex(Arm.Hand), true, Left});
            if (HasLegs)
                Chains.Add({Ref.FindBoneIndex(Leg.Thigh), Ref.FindBoneIndex(Leg.Calf), Ref.FindBoneIndex(Leg.Foot), false, Left});
        }
        for (const auto& Chain : Chains)
        {
            if (Chain.Upper < 0 || Chain.Lower < 0 || Chain.End < 0 ||
                Ref.GetParentIndex(Chain.Lower) != Chain.Upper || Ref.GetParentIndex(Chain.End) != Chain.Lower)
                return false;
            if (!Chain.bArm)
            {
                auto Position = [&](int32 I)
                {
                    FTransform T = Ref.GetRefBonePose()[I];
                    while ((I = Ref.GetParentIndex(I)) != INDEX_NONE) T *= Ref.GetRefBonePose()[I];
                    return T.GetLocation().Z;
                };
                Span += .5f * (Position(Chain.Upper) - Position(Chain.End));
            }
        }
    }
    return true;
}

void UCharacterAppearance::ClearParts()
{
    auto* Leader = Definition ? Part(Definition->Body.Slot) : nullptr;
    if (Leader)
    {
        if (PoseHandle.IsValid()) Leader->UnregisterOnBoneTransformsFinalizedDelegate(PoseHandle);
        SetFirstPerson(false);
        Leader->ClearMorphTargets();
        Leader->EmptyOverrideMaterials();
        Leader->SetOverlayMaterial(nullptr);
    }
    PoseHandle.Reset();
    for (auto& Entry : Components)
        if (Entry.Value && Entry.Value != Leader) Entry.Value->DestroyComponent();
    Components.Reset();
    FaceMaterials.Reset();
    Limbs.Reset();
    ArmRatioLeft = ArmRatioRight = LegRatio = 1.f;
    LegSpan = 0.f;
}

bool UCharacterAppearance::ChangeDefinition(UCharacterDefinition* Next, USkeletalMeshComponent* Leader)
{
    TArray<FLimb> Chains;
    float Span = 0.f;
    if (!Next || !Leader || !PrepareRig(*Next, Chains, Span)) return false;
    const bool FirstPerson = bFirstPerson;
    ClearParts();
    bFirstPerson = FirstPerson;
    Definition = Next;
    Limbs = MoveTemp(Chains);
    LegSpan = Span;
    Registry = Definition->MakeSchema();
    BuildParts(Leader);
    return true;
}

bool UCharacterAppearance::InitializeParts(USkeletalMeshComponent* Leader)
{
    return Components.IsEmpty() && ChangeDefinition(Definition, Leader);
}

void UCharacterAppearance::BuildParts(USkeletalMeshComponent* Leader)
{
    const auto AddPart = [&](FName Slot)
    {
        if (Slot.IsNone() || Components.Contains(Slot)) return;
        auto* Piece = NewObject<USkeletalMeshComponent>(GetOwner());
        Piece->SetupAttachment(Leader);
        Piece->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Piece->RegisterComponent();
        Components.Add(Slot, Piece);
    };
    Leader->SetSkeletalMesh(Definition->Body.Mesh);
    Components.Add(Definition->Body.Slot, Leader);
    if (!Limbs.IsEmpty())
    {
        PoseHandle = Leader->RegisterOnBoneTransformsFinalizedDelegate(
            FOnBoneTransformsFinalizedMultiCast::FDelegate::CreateUObject(this, &UCharacterAppearance::ApplyProportions));
    }
    for (const auto& Piece : Definition->BaseParts) AddPart(Piece.Slot);
    for (const auto& Outfit : Definition->Outfits)
    {
        for (const auto& Piece : Outfit.Parts) AddPart(Piece.Slot);
    }
}

bool UCharacterAppearance::ApplyPreset(const FCharacterPreset& Preset)
{
    if (!Definition) return false;
    FCharacterPreset Resolved = Preset;
    if (!Resolved.Migrate(Registry, true)) return false;
    auto* Leader = Part(Definition->Body.Slot);
    if (!Leader) return false;
    ArmRatioLeft = Resolved.ArmRatio(Registry, ECharacterBodySide::Left);
    ArmRatioRight = Resolved.ArmRatio(Registry, ECharacterBodySide::Right);
    for (const auto& P : Registry.Parameters)
        if (P.Mapping == ECharacterMapping::BoneLength && P.Target == "LegLength")
            LegRatio = Resolved.Values.FindChecked(P.Id) / 100.f;
    const auto* Outfit = Definition->Outfits.FindByPredicate([&](const auto& O) { return O.Id == Resolved.Outfit; });
    const auto* Palette = Definition->Palettes.FindByPredicate([&](const auto& P) { return P.Id == Resolved.Palette; });

    TMap<FName, const FCharacterPart*> Desired;
    Desired.Add(Definition->Body.Slot, &Definition->Body);
    for (const auto& Piece : Definition->BaseParts)
    {
        if (Piece.Slot != Definition->Body.Slot && Piece.Mesh) Desired.Add(Piece.Slot, &Piece);
    }
    if (Outfit)
    {
        for (const auto& Piece : Outfit->Parts)
        {
            if (Piece.Slot == Definition->Body.Slot) continue;
            if (const auto* Selected = Definition->ResolveGarment(Piece))
            {
                Desired.Add(Piece.Slot, Selected);
            }
        }
    }

    HiddenSlots.Reset();
    OutlineSlots.Reset();
    FaceMaterials.Reset();
    for (const auto& Entry : Components)
    {
        USkeletalMeshComponent* Mesh = Entry.Value;
        const FCharacterPart* Piece = Desired.FindRef(Entry.Key);
        USkeletalMesh* Asset = Piece ? Piece->Mesh.Get() : nullptr;
        if (Mesh->GetSkeletalMeshAsset() != Asset)
        {
            Mesh->EmptyOverrideMaterials();
            Mesh->SetSkeletalMesh(Asset);
            if (Mesh != Leader) Mesh->SetLeaderPoseComponent(Leader, true);
        }
        if (!Asset) continue;
        if (Piece->bHideInFirstPerson) HiddenSlots.Add(Entry.Key);
        if (Piece->bOutline) OutlineSlots.Add(Entry.Key);
        for (const auto& Surface : Piece->Surfaces)
        {
            if (!Asset->GetMaterials().IsValidIndex(Surface.Index)) continue;
            UMaterialInterface* Parent = Surface.Material ? Surface.Material.Get() :
                Asset->GetMaterials()[Surface.Index].MaterialInterface.Get();
            if (!Parent) continue;
            auto* MID = Cast<UMaterialInstanceDynamic>(Mesh->GetMaterial(Surface.Index));
            if (!MID || MID->Parent != Parent)
            {
                MID = Mesh->CreateDynamicMaterialInstance(Surface.Index, Parent);
            }
            if (!MID) continue;
            if (Surface.bFaceLighting) FaceMaterials.Add(MID);
            const auto* Color = Palette ? Palette->Colors.Find(Surface.Channel) : nullptr;
            if (!Color && !Definition->Palettes.IsEmpty()) Color = Definition->Palettes[0].Colors.Find(Surface.Channel);
            if (Color) MID->SetVectorParameterValue(Surface.Parameter, *Color);
        }
        for (const auto& Def : Registry.Parameters)
        {
            if (!Def.Slot.IsNone() && Def.Slot != Entry.Key) continue;
            const float Weight = Def.Normalize(Resolved.Values.FindChecked(Def.Id));
            if (Def.Mapping == ECharacterMapping::Morph && Asset->FindMorphTarget(Def.Target))
            {
                const float Morph = Def.Minimum < 0 && Def.Initial == 0 && Def.Maximum == -Def.Minimum
                    ? Resolved.Values.FindChecked(Def.Id) / Def.Maximum : Weight;
                Mesh->SetMorphTarget(Def.Target, Morph);
            }
            else if (Def.Mapping == ECharacterMapping::Color)
            {
                const auto Color = FMath::Lerp(Def.Low, Def.High, Weight);
                Mesh->SetVectorParameterValueOnMaterials(Def.Target, FVector(Color.R, Color.G, Color.B));
            }
        }
    }
    SetFirstPerson(bFirstPerson);
    SetOutline(bOutlined);
    return true;
}

void UCharacterAppearance::SetFirstPerson(bool bEnabled)
{
    bFirstPerson = bEnabled;
    for (const auto& Entry : Components)
    {
        Entry.Value->SetHiddenInGame(bEnabled && HiddenSlots.Contains(Entry.Key));
    }
    if (Definition && Definition->bIntegratedHead)
    {
        if (auto* Body = Part(Definition->Body.Slot))
        {
            if (bEnabled) Body->HideBoneByName(Definition->HeadBone, PBO_None);
            else Body->UnHideBoneByName(Definition->HeadBone);
        }
    }
}

void UCharacterAppearance::SetOutline(bool bEnabled)
{
    bOutlined = bEnabled && Definition && Definition->OutlineMaterial;
    for (const auto& Entry : Components)
    {
        Entry.Value->SetOverlayMaterial(bOutlined && OutlineSlots.Contains(Entry.Key) ?
            Definition->OutlineMaterial.Get() : nullptr);
    }
}

void UCharacterAppearance::SetKeyLightDirection(const FVector& WorldDirection)
{
    if (FaceMaterials.IsEmpty()) return;
    const auto* Body = Part(Definition->Body.Slot);
    const FVector Direction = Body->GetSocketTransform(Definition->HeadBone)
        .InverseTransformVectorNoScale(WorldDirection.GetSafeNormal());
    for (UMaterialInstanceDynamic* MID : FaceMaterials)
    {
        MID->SetVectorParameterValue(TEXT("HeadLight"), FLinearColor(Direction.X, Direction.Y, Direction.Z));
    }
}

void UCharacterAppearance::ApplyProportions()
{
    auto* Leader = Part(Definition->Body.Slot);
    if (!Leader || Leader->GetSkeletalMeshAsset() != Definition->Body.Mesh) return;
    const auto& Ref = Definition->Body.Mesh->GetRefSkeleton();
    // FinalizeBoneTransform runs on the game thread after UE swaps its two buffers.
    // The editable buffer now belongs to the next frame. Adjust only the just-published
    // pose on this mutable leader, before its followers and render data are updated.
    check(IsInGameThread());
    auto& Pose = const_cast<TArray<FTransform>&>(Leader->GetComponentSpaceTransforms());
    const TArrayView<const FTransform> Local = bFittingPose ?
        MakeArrayView(Ref.GetRefBonePose()) : Leader->GetBoneSpaceTransformsView();
    if (Pose.Num() != Ref.GetNum() || Local.Num() != Pose.Num()) return;

    // Rebuild from the unscaled local pose every time. A single uniform factor on
    // the upper joint also scales the lower segment. Cancel it at wrist/ankle.
    for (int32 I = 0; I < Pose.Num(); ++I)
    {
        FTransform T = Local[I];
        for (const auto& Limb : Limbs)
        {
            const double Ratio = Limb.bArm ? (Limb.bLeft ? ArmRatioLeft : ArmRatioRight) : LegRatio;
            if (I == Limb.Upper) T.MultiplyScale3D(FVector(Ratio));
            if (I == Limb.End) T.MultiplyScale3D(FVector(1. / Ratio));
        }
        const int32 Parent = Ref.GetParentIndex(I);
        Pose[I] = Parent == INDEX_NONE ? T : T * Pose[Parent];
    }
    if (bFittingPose && FittingPoseOverride) FittingPoseOverride(*Leader, MakeArrayView(Pose));
}

void UCharacterAppearance::EndPlay(const EEndPlayReason::Type Reason)
{
    if (PoseHandle.IsValid() && Definition)
    {
        if (auto* Leader = Part(Definition->Body.Slot))
        {
            Leader->UnregisterOnBoneTransformsFinalizedDelegate(PoseHandle);
        }
        PoseHandle.Reset();
    }
    Super::EndPlay(Reason);
}
