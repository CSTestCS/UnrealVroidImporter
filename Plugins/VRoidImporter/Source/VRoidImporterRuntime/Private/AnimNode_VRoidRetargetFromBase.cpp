#include "AnimNode_VRoidRetargetFromBase.h"
#include "VRoidModelData.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimInstanceProxy.h"
#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "GameFramework/Actor.h"

namespace
{
	const UVRoidModelData* FindModelData(USkeletalMesh* Mesh)
	{
		return Mesh ? Cast<UVRoidModelData>(Mesh->GetAssetUserDataOfClass(UVRoidModelData::StaticClass())) : nullptr;
	}

	USkeleton* GetMeshSkeleton(USkeletalMesh* Mesh)
	{
PRAGMA_DISABLE_DEPRECATION_WARNINGS
		return Mesh ? Mesh->Skeleton : nullptr;
PRAGMA_ENABLE_DEPRECATION_WARNINGS
	}

	/** A component counts as the animation source if it plays a mesh of the base skeleton. */
	bool IsBaseComponent(USkeletalMeshComponent* Candidate, const UVRoidModelData* ChildData)
	{
		if (!Candidate || !Candidate->SkeletalMesh)
		{
			return false;
		}
		USkeleton* Skeleton = GetMeshSkeleton(Candidate->SkeletalMesh);
		if (Skeleton && !ChildData->BaseSkeleton.IsNull() && FSoftObjectPath(Skeleton) == ChildData->BaseSkeleton.ToSoftObjectPath())
		{
			return true;
		}
		const UVRoidModelData* CandidateData = FindModelData(Candidate->SkeletalMesh);
		return CandidateData && CandidateData->bIsBaseModel;
	}
}

void FAnimNode_VRoidRetargetFromBase::Initialize_AnyThread(const FAnimationInitializeContext& Context)
{
	FAnimNode_Base::Initialize_AnyThread(Context);
	Source.Initialize(Context);
	GetEvaluateGraphExposedInputs().Execute(Context);
	bNeedsRebind = true;
}

void FAnimNode_VRoidRetargetFromBase::CacheBones_AnyThread(const FAnimationCacheBonesContext& Context)
{
	Source.CacheBones(Context);
	bNeedsRebind = true;
}

void FAnimNode_VRoidRetargetFromBase::SetBaseAnimation(UAnimSequence* InAnimation, bool bInLoop, float InPlayRate, bool bRestart)
{
	BaseAnimation = InAnimation;
	bLoop = bInLoop;
	PlayRate = InPlayRate;
	if (bRestart)
	{
		SequenceTime = 0.f;
	}
}

void FAnimNode_VRoidRetargetFromBase::BuildRig(const FReferenceSkeleton& RefSkeleton, const UObject* Key)
{
	Rig = FVRoidRetargetSourceRig();
	Rig.Key = Key;
	const int32 Num = RefSkeleton.GetRawBoneNum();
	Rig.Names.SetNum(Num);
	Rig.Parents.SetNum(Num);
	Rig.RefLocal = RefSkeleton.GetRawRefBonePose();
	Rig.RefCS.SetNum(Num);
	for (int32 i = 0; i < Num; ++i)
	{
		Rig.Names[i] = RefSkeleton.GetBoneName(i);
		Rig.Parents[i] = RefSkeleton.GetParentIndex(i);
		Rig.RefCS[i] = Rig.Parents[i] != INDEX_NONE ? Rig.RefLocal[i] * Rig.RefCS[Rig.Parents[i]] : Rig.RefLocal[i];
	}
	bNeedsRebind = true;
}

void FAnimNode_VRoidRetargetFromBase::PreUpdate(const UAnimInstance* InAnimInstance)
{
	USkeletalMeshComponent* Component = InAnimInstance ? InAnimInstance->GetSkelMeshComponent() : nullptr;

	const UVRoidModelData* Data = ModelDataOverride ? ModelDataOverride : FindModelData(Component ? Component->SkeletalMesh : nullptr);
	if (Data != PendingData)
	{
		PendingData = Data;
		bNeedsRebind = true;
	}

	Mode = EVRoidRetargetSourceMode::None;
	if (!Component || !Data || Data->bIsBaseModel)
	{
		return; // the base model itself is never retargeted
	}

	// 1) A component of the base skeleton on the same actor
	USkeletalMeshComponent* NewDriver = nullptr;
	if (bFollowBaseComponent)
	{
		USkeletalMeshComponent* Cached = Driver.Get();
		if (Cached && Cached != Component && IsBaseComponent(Cached, Data) && Cached->GetOwner() == Component->GetOwner())
		{
			NewDriver = Cached;
		}
		if (!NewDriver)
		{
			USkeletalMeshComponent* Parent = Cast<USkeletalMeshComponent>(Component->GetAttachParent());
			if (Parent && Parent != Component && IsBaseComponent(Parent, Data))
			{
				NewDriver = Parent;
			}
		}
		if (!NewDriver)
		{
			if (AActor* Owner = Component->GetOwner())
			{
				TInlineComponentArray<USkeletalMeshComponent*> Components(Owner);
				for (USkeletalMeshComponent* Candidate : Components)
				{
					if (Candidate != Component && IsBaseComponent(Candidate, Data))
					{
						NewDriver = Candidate;
						break;
					}
				}
			}
		}
	}

	if (NewDriver)
	{
		if (Driver.Get() != NewDriver)
		{
			Driver = NewDriver;
			// Evaluate the base before this model so the copied pose is the current one.
			Component->AddTickPrerequisiteComponent(NewDriver);
		}
		USkeletalMesh* DriverMesh = NewDriver->SkeletalMesh;
		if (Rig.Key != DriverMesh)
		{
PRAGMA_DISABLE_DEPRECATION_WARNINGS
			BuildRig(DriverMesh->RefSkeleton, DriverMesh);
PRAGMA_ENABLE_DEPRECATION_WARNINGS
		}
		const TArray<FTransform>& Pose = NewDriver->GetComponentSpaceTransforms();
		if (Pose.Num() == Rig.Names.Num())
		{
			DriverCS = Pose;
			Mode = EVRoidRetargetSourceMode::Component;
			return;
		}
	}

	// 2) A base animation sequence played directly
	if (BaseAnimation && BaseAnimation->GetSkeleton())
	{
		USkeleton* Skeleton = BaseAnimation->GetSkeleton();
		if (Rig.Key != Skeleton)
		{
			BuildRig(Skeleton->GetReferenceSkeleton(), Skeleton);
		}
		ActiveSequence = BaseAnimation;
		Mode = EVRoidRetargetSourceMode::Sequence;
	}
}

void FAnimNode_VRoidRetargetFromBase::Update_AnyThread(const FAnimationUpdateContext& Context)
{
	GetEvaluateGraphExposedInputs().Execute(Context);
	Source.Update(Context);

	if (Mode == EVRoidRetargetSourceMode::Sequence && ActiveSequence)
	{
PRAGMA_DISABLE_DEPRECATION_WARNINGS
		const float Length = ActiveSequence->SequenceLength;
PRAGMA_ENABLE_DEPRECATION_WARNINGS
		SequenceTime += Context.GetDeltaTime() * PlayRate;
		if (Length > 0.f)
		{
			SequenceTime = bLoop ? FMath::Fmod(SequenceTime, Length) : FMath::Clamp(SequenceTime, 0.f, Length);
			if (SequenceTime < 0.f)
			{
				SequenceTime += Length;
			}
		}
	}
}

void FAnimNode_VRoidRetargetFromBase::Rebind(const FBoneContainer& BC)
{
	bNeedsRebind = false;
	ActiveData = PendingData;
	NumMappedBones = 0;
	ChildHips = INDEX_NONE;
	SourceHips = INDEX_NONE;
	HipsScale = 1.f;

	const int32 NumBones = BC.GetCompactPoseNumBones();
	ChildToSource.Init(INDEX_NONE, NumBones);
	ChildRefCS.SetNum(NumBones);
	for (int32 i = 0; i < NumBones; ++i)
	{
		const FCompactPoseBoneIndex Index(i);
		const FCompactPoseBoneIndex Parent = BC.GetParentBoneIndex(Index);
		ChildRefCS[i] = Parent.IsValid() ? BC.GetRefPoseTransform(Index) * ChildRefCS[Parent.GetInt()] : BC.GetRefPoseTransform(Index);
	}

	if (!ActiveData || Rig.Names.Num() == 0)
	{
		return;
	}

	auto ChildIndex = [&BC](const FName& Name) -> int32
	{
		const int32 MeshIndex = Name.IsNone() ? INDEX_NONE : BC.GetPoseBoneIndexForBoneName(Name);
		return MeshIndex == INDEX_NONE ? INDEX_NONE : BC.MakeCompactPoseIndex(FMeshPoseBoneIndex(MeshIndex)).GetInt();
	};
	auto SourceIndex = [this](const FName& Name) -> int32
	{
		return Rig.Names.IndexOfByKey(Name);
	};
	auto Map = [this](int32 Child, int32 Src)
	{
		if (ChildToSource.IsValidIndex(Child) && Rig.Names.IsValidIndex(Src) && ChildToSource[Child] == INDEX_NONE)
		{
			ChildToSource[Child] = Src;
			++NumMappedBones;
		}
	};

	// Root follows the base root (turning / root rotation), never its translation.
	if (NumBones > 0)
	{
		Map(0, 0);
	}

	// Humanoid bones are matched through their VRM humanoid name, so skeletons may differ
	// (different names, missing or extra intermediate bones).
	for (const TPair<FName, FName>& Pair : ActiveData->HumanoidBones)
	{
		const FName* BaseName = ActiveData->BaseHumanoidBones.Find(Pair.Key);
		Map(ChildIndex(Pair.Value), SourceIndex(BaseName ? *BaseName : Pair.Value));
	}

	if (bRetargetMatchingNonHumanoidBones)
	{
		const FReferenceSkeleton& RefSkeleton = BC.GetReferenceSkeleton();
		for (int32 i = 0; i < NumBones; ++i)
		{
			if (ChildToSource[i] == INDEX_NONE)
			{
				const int32 MeshIndex = BC.MakeMeshPoseIndex(FCompactPoseBoneIndex(i)).GetInt();
				Map(i, SourceIndex(RefSkeleton.GetBoneName(MeshIndex)));
			}
		}
	}

	ChildHips = ChildIndex(ActiveData->HipsBone);
	if (ChildToSource.IsValidIndex(ChildHips))
	{
		SourceHips = ChildToSource[ChildHips];
		if (Rig.RefCS.IsValidIndex(SourceHips))
		{
			const float SourceHeight = Rig.RefCS[SourceHips].GetLocation().Z;
			const float ChildHeight = ChildRefCS[ChildHips].GetLocation().Z;
			HipsScale = SourceHeight > 1.f ? ChildHeight / SourceHeight : 1.f;
		}
	}
}

void FAnimNode_VRoidRetargetFromBase::EvaluateSequence()
{
	const int32 Num = Rig.Names.Num();
	SequenceLocal = Rig.RefLocal;
	const TArray<FTrackToSkeletonMap>& Tracks = ActiveSequence->GetCompressedTrackToSkeletonMapTable();
	for (int32 Track = 0; Track < Tracks.Num(); ++Track)
	{
		const int32 Bone = Tracks[Track].BoneTreeIndex;
		if (SequenceLocal.IsValidIndex(Bone))
		{
			ActiveSequence->GetBoneTransform(SequenceLocal[Bone], Track, SequenceTime, false);
		}
	}
	SequenceCS.SetNum(Num);
	for (int32 i = 0; i < Num; ++i)
	{
		const int32 Parent = Rig.Parents[i];
		SequenceCS[i] = Parent != INDEX_NONE ? SequenceLocal[i] * SequenceCS[Parent] : SequenceLocal[i];
	}
}

void FAnimNode_VRoidRetargetFromBase::Evaluate_AnyThread(FPoseContext& Output)
{
	Source.Evaluate(Output);

	if (bNeedsRebind || ActiveData != PendingData)
	{
		Rebind(Output.Pose.GetBoneContainer());
	}

	const float BlendAlpha = FMath::Clamp(Alpha, 0.f, 1.f);
	if (Mode == EVRoidRetargetSourceMode::None || !ActiveData || NumMappedBones == 0 || BlendAlpha <= 0.f)
	{
		return;
	}

	const TArray<FTransform>* SourceCS = nullptr;
	if (Mode == EVRoidRetargetSourceMode::Component)
	{
		SourceCS = &DriverCS;
	}
	else if (ActiveSequence)
	{
		EvaluateSequence();
		SourceCS = &SequenceCS;
	}
	if (!SourceCS || SourceCS->Num() != Rig.RefCS.Num())
	{
		return;
	}

	FCompactPose& Pose = Output.Pose;
	const FBoneContainer& BC = Pose.GetBoneContainer();
	ScratchCS.SetNum(Pose.GetNumBones());

	for (const FCompactPoseBoneIndex BoneIndex : Pose.ForEachBoneIndex())
	{
		const int32 i = BoneIndex.GetInt();
		const FCompactPoseBoneIndex Parent = BC.GetParentBoneIndex(BoneIndex);
		const FTransform ParentCS = Parent.IsValid() ? ScratchCS[Parent.GetInt()] : FTransform::Identity;
		FTransform Local = Pose[BoneIndex];

		const int32 Src = ChildToSource.IsValidIndex(i) ? ChildToSource[i] : INDEX_NONE;
		if (Src != INDEX_NONE)
		{
			// Rotation of the base bone relative to its rest pose, applied on top of this model's rest pose.
			const FQuat Delta = (*SourceCS)[Src].GetRotation() * Rig.RefCS[Src].GetRotation().Inverse();
			const FQuat TargetCS = Delta * ChildRefCS[i].GetRotation();
			const FQuat NewLocal = (ParentCS.GetRotation().Inverse() * TargetCS).GetNormalized();
			Local.SetRotation(BlendAlpha >= 1.f ? NewLocal : FQuat::Slerp(Local.GetRotation(), NewLocal, BlendAlpha).GetNormalized());

			// Translation and scale stay this model's own; only the hips move, scaled to this model's size.
			if (i == ChildHips && bApplyHipsMotion && Src == SourceHips)
			{
				const FVector Offset = ((*SourceCS)[Src].GetLocation() - Rig.RefCS[Src].GetLocation()) * HipsScale;
				const FVector Target = ParentCS.InverseTransformPosition(ChildRefCS[i].GetLocation() + Offset);
				Local.SetTranslation(FMath::Lerp(Local.GetTranslation(), Target, BlendAlpha));
			}
			Pose[BoneIndex] = Local;
		}
		ScratchCS[i] = Local * ParentCS;
	}
}

void FAnimNode_VRoidRetargetFromBase::GatherDebugData(FNodeDebugData& DebugData)
{
	FString DebugLine = DebugData.GetNodeName(this);
	const TCHAR* ModeName = Mode == EVRoidRetargetSourceMode::Component ? TEXT("base component") : (Mode == EVRoidRetargetSourceMode::Sequence ? TEXT("base animation") : TEXT("no source"));
	DebugLine += FString::Printf(TEXT("(%s, %d bones)"), ModeName, NumMappedBones);
	DebugData.AddDebugItem(DebugLine);
	Source.GatherDebugData(DebugData.BranchFlow(1.f));
}
