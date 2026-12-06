#include "AnimNode_VRoidPostProcess.h"
#include "VRoidModelData.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimInstanceProxy.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "BonePose.h"

FAnimNode_VRoidPostProcess::FAnimNode_VRoidPostProcess()
{
}

void FAnimNode_VRoidPostProcess::Initialize_AnyThread(const FAnimationInitializeContext& Context)
{
	FAnimNode_Base::Initialize_AnyThread(Context);
	Source.Initialize(Context);
	GetEvaluateGraphExposedInputs().Execute(Context);

	if (PendingData == nullptr)
	{
		const UVRoidModelData* Found = ModelDataOverride;
		if (!Found)
		{
			if (USkeletalMeshComponent* Comp = Context.AnimInstanceProxy->GetSkelMeshComponent())
			{
				if (USkeletalMesh* Mesh = Comp->SkeletalMesh)
				{
					Found = Cast<UVRoidModelData>(Mesh->GetAssetUserDataOfClass(UVRoidModelData::StaticClass()));
				}
			}
		}
		PendingData = Found;
	}

	AccumulatedDeltaTime = 0.f;
	bNeedsRebind = true;
	bResetRequested = true;
}

void FAnimNode_VRoidPostProcess::CacheBones_AnyThread(const FAnimationCacheBonesContext& Context)
{
	Source.CacheBones(Context);
	bNeedsRebind = true;
}

void FAnimNode_VRoidPostProcess::PreUpdate(const UAnimInstance* InAnimInstance)
{
	const UVRoidModelData* Found = ModelDataOverride;
	if (!Found && InAnimInstance)
	{
		if (USkeletalMeshComponent* Comp = InAnimInstance->GetSkelMeshComponent())
		{
			if (USkeletalMesh* Mesh = Comp->SkeletalMesh)
			{
				Found = Cast<UVRoidModelData>(Mesh->GetAssetUserDataOfClass(UVRoidModelData::StaticClass()));
			}
		}
	}
	if (Found != PendingData)
	{
		PendingData = Found;
		bNeedsRebind = true;
	}
}

void FAnimNode_VRoidPostProcess::Update_AnyThread(const FAnimationUpdateContext& Context)
{
	GetEvaluateGraphExposedInputs().Execute(Context);
	Source.Update(Context);
	AccumulatedDeltaTime += Context.GetDeltaTime();
}

void FAnimNode_VRoidPostProcess::Rebind(const FBoneContainer& BC)
{
	bNeedsRebind = false;
	bResetRequested = true;
	ActiveData = PendingData;
	BoundChains.Reset();
	BoundColliders.Reset();
	RootIndex = INDEX_NONE;
	HipsIndex = INDEX_NONE;

	if (!ActiveData)
	{
		return;
	}

	auto ToCompact = [&BC](const FName& Name) -> int32
	{
		if (Name.IsNone())
		{
			return INDEX_NONE;
		}
		const int32 MeshIndex = BC.GetPoseBoneIndexForBoneName(Name);
		if (MeshIndex == INDEX_NONE)
		{
			return INDEX_NONE;
		}
		return BC.MakeCompactPoseIndex(FMeshPoseBoneIndex(MeshIndex)).GetInt();
	};

	RootIndex = ToCompact(ActiveData->RootBone);
	if (RootIndex == INDEX_NONE)
	{
		RootIndex = 0;
	}
	HipsIndex = ToCompact(ActiveData->HipsBone);

	// Colliders
	TArray<int32> ColliderRemap;
	ColliderRemap.Init(INDEX_NONE, ActiveData->Colliders.Num());
	for (int32 i = 0; i < ActiveData->Colliders.Num(); ++i)
	{
		const FVRoidSpringCollider& C = ActiveData->Colliders[i];
		const int32 Bone = ToCompact(C.BoneName);
		if (Bone == INDEX_NONE)
		{
			continue;
		}
		FBoundCollider& B = BoundColliders.AddDefaulted_GetRef();
		B.Bone = Bone;
		B.Offset = C.Offset;
		B.Tail = C.Tail;
		B.Radius = C.Radius;
		B.bCapsule = C.bCapsule;
		ColliderRemap[i] = BoundColliders.Num() - 1;
	}
	WorldColliders.SetNum(BoundColliders.Num());

	// Chains
	for (const FVRoidSpringChain& Chain : ActiveData->Chains)
	{
		FBoundChain Bound;
		Bound.Center = ToCompact(Chain.CenterBone);

		for (int32 GroupIndex : Chain.ColliderGroups)
		{
			if (!ActiveData->ColliderGroups.IsValidIndex(GroupIndex))
			{
				continue;
			}
			for (int32 ColliderIndex : ActiveData->ColliderGroups[GroupIndex].Colliders)
			{
				if (ColliderRemap.IsValidIndex(ColliderIndex) && ColliderRemap[ColliderIndex] != INDEX_NONE)
				{
					Bound.Colliders.AddUnique(ColliderRemap[ColliderIndex]);
				}
			}
		}

		for (const FVRoidSpringJoint& Joint : Chain.Joints)
		{
			const int32 Bone = ToCompact(Joint.BoneName);
			if (Bone == INDEX_NONE || Bone == RootIndex)
			{
				continue;
			}
			const float Length = Joint.TailOffset.Size();
			if (Length <= KINDA_SMALL_NUMBER)
			{
				continue;
			}
			const FCompactPoseBoneIndex CompactBone(Bone);
			FBoundJoint& B = Bound.Joints.AddDefaulted_GetRef();
			B.Bone = Bone;
			B.Parent = BC.GetParentBoneIndex(CompactBone).GetInt();
			B.InitLocalRotation = BC.GetRefPoseTransform(CompactBone).GetRotation();
			B.BoneAxis = Joint.TailOffset / Length;
			B.Length = Length;
			B.HitRadius = Joint.HitRadius;
			B.Stiffness = Joint.Stiffness;
			B.GravityPower = Joint.GravityPower;
			B.GravityDir = Joint.GravityDir;
			B.DragForce = Joint.DragForce;
		}

		if (Bound.Joints.Num() > 0)
		{
			BoundChains.Add(MoveTemp(Bound));
		}
	}
}

void FAnimNode_VRoidPostProcess::Evaluate_AnyThread(FPoseContext& Output)
{
	Source.Evaluate(Output);

	if (bNeedsRebind)
	{
		Rebind(Output.Pose.GetBoneContainer());
	}

	const float DeltaTime = FMath::Clamp(AccumulatedDeltaTime, 0.f, MaxDeltaTime);
	AccumulatedDeltaTime = 0.f;

	if (!ActiveData)
	{
		return;
	}

	FCompactPose& Pose = Output.Pose;
	const FBoneContainer& BC = Pose.GetBoneContainer();

	if (bRotationOnly)
	{
		for (const FCompactPoseBoneIndex BoneIndex : Pose.ForEachBoneIndex())
		{
			const int32 Index = BoneIndex.GetInt();
			if (Index == RootIndex && bKeepRootTranslation)
			{
				continue;
			}
			const FTransform& Ref = BC.GetRefPoseTransform(BoneIndex);
			FTransform& Bone = Pose[BoneIndex];
			if (!(Index == HipsIndex && bKeepHipsTranslation))
			{
				Bone.SetTranslation(Ref.GetTranslation());
			}
			Bone.SetScale3D(Ref.GetScale3D());
		}
	}

	if (bEnableSpringBones && BoundChains.Num() > 0)
	{
		SimulateSprings(Output, DeltaTime);
	}
}

void FAnimNode_VRoidPostProcess::SimulateSprings(FPoseContext& Output, float DeltaTime)
{
	const FTransform ComponentToWorld = Output.AnimInstanceProxy->GetComponentTransform();
	const float WorldScale = ComponentToWorld.GetMaximumAxisScale();
	// VRM forces are expressed in metres; Unreal works in centimetres.
	const float UnitScale = 100.f * WorldScale;

	// Teleport detection
	const FVector ComponentLocation = ComponentToWorld.GetLocation();
	if (bHasLastComponentLocation && TeleportDistance > 0.f &&
		FVector::DistSquared(ComponentLocation, LastComponentLocation) > FMath::Square(TeleportDistance))
	{
		bResetRequested = true;
	}
	LastComponentLocation = ComponentLocation;
	bHasLastComponentLocation = true;

	const bool bReset = bResetRequested;
	bResetRequested = false;

	FCSPose<FCompactPose> CSPose;
	CSPose.InitPose(Output.Pose);

	// Colliders follow body bones which are not affected by springs; resolve them once.
	for (int32 i = 0; i < BoundColliders.Num(); ++i)
	{
		const FBoundCollider& C = BoundColliders[i];
		const FTransform BoneWorld = CSPose.GetComponentSpaceTransform(FCompactPoseBoneIndex(C.Bone)) * ComponentToWorld;
		FWorldCollider& W = WorldColliders[i];
		W.Pos = BoneWorld.TransformPosition(C.Offset);
		W.Tail = BoneWorld.TransformPosition(C.Tail);
		W.Radius = C.Radius * WorldScale;
		W.bCapsule = C.bCapsule;
		W.bValid = true;
	}

	TArray<FBoneTransform> SingleBone;
	SingleBone.Reserve(1);

	for (FBoundChain& Chain : BoundChains)
	{
		const FTransform CenterWorld = Chain.Center != INDEX_NONE
			? CSPose.GetComponentSpaceTransform(FCompactPoseBoneIndex(Chain.Center)) * ComponentToWorld
			: FTransform::Identity;

		for (FBoundJoint& Joint : Chain.Joints)
		{
			const FCompactPoseBoneIndex BoneIndex(Joint.Bone);
			const FTransform BoneCS = CSPose.GetComponentSpaceTransform(BoneIndex);
			const FTransform BoneWorld = BoneCS * ComponentToWorld;
			const FVector Position = BoneWorld.GetLocation();

			const FQuat ParentRotation = Joint.Parent != INDEX_NONE
				? (CSPose.GetComponentSpaceTransform(FCompactPoseBoneIndex(Joint.Parent)) * ComponentToWorld).GetRotation()
				: ComponentToWorld.GetRotation();

			// Rest orientation of the joint: parent's current rotation * initial local rotation (UniVRM)
			const FQuat RestRotation = ParentRotation * Joint.InitLocalRotation;
			const FVector RestAxis = RestRotation.RotateVector(Joint.BoneAxis);
			const float Length = Joint.Length * WorldScale;

			if (bReset || !Joint.bInitialized)
			{
				const FVector Tail = Position + RestAxis * Length;
				Joint.CurrentTail = CenterWorld.InverseTransformPosition(Tail);
				Joint.PrevTail = Joint.CurrentTail;
				Joint.bInitialized = true;
			}

			const FVector CurrentTail = CenterWorld.TransformPosition(Joint.CurrentTail);
			const FVector PrevTail = CenterWorld.TransformPosition(Joint.PrevTail);
			FVector NextTail = CurrentTail;

			if (DeltaTime > 0.f)
			{
				// Verlet integration (identical to UniVRM VRMSpringBoneLogic / VRMC_springBone)
				NextTail = CurrentTail
					+ (CurrentTail - PrevTail) * (1.f - Joint.DragForce)
					+ RestAxis * (Joint.Stiffness * DeltaTime * UnitScale)
					+ Joint.GravityDir * (Joint.GravityPower * DeltaTime * UnitScale)
					+ ExternalForce * (DeltaTime * UnitScale);

				// Length constraint
				NextTail = Position + (NextTail - Position).GetSafeNormal() * Length;

				// Collision
				const float JointRadius = Joint.HitRadius * WorldScale;
				for (int32 ColliderIndex : Chain.Colliders)
				{
					const FWorldCollider& C = WorldColliders[ColliderIndex];
					if (!C.bValid)
					{
						continue;
					}
					const FVector ColliderPos = C.bCapsule ? FMath::ClosestPointOnSegment(NextTail, C.Pos, C.Tail) : C.Pos;
					const float R = JointRadius + C.Radius;
					const FVector Delta = NextTail - ColliderPos;
					const float DistSq = Delta.SizeSquared();
					if (DistSq <= R * R)
					{
						const FVector Normal = DistSq > SMALL_NUMBER ? Delta / FMath::Sqrt(DistSq) : RestAxis;
						const FVector PosFromCollider = ColliderPos + Normal * R;
						NextTail = Position + (PosFromCollider - Position).GetSafeNormal() * Length;
					}
				}

				Joint.PrevTail = CenterWorld.InverseTransformPosition(CurrentTail);
				Joint.CurrentTail = CenterWorld.InverseTransformPosition(NextTail);
			}

			const FVector To = NextTail - Position;
			if (To.IsNearlyZero())
			{
				continue;
			}

			const FQuat Delta = FQuat::FindBetweenVectors(RestAxis, To);
			const FQuat NewWorldRotation = (Delta * RestRotation).GetNormalized();

			FTransform NewBoneCS = BoneCS;
			NewBoneCS.SetRotation((ComponentToWorld.GetRotation().Inverse() * NewWorldRotation).GetNormalized());

			SingleBone.Reset();
			SingleBone.Add(FBoneTransform(BoneIndex, NewBoneCS));
			CSPose.SafeSetCSBoneTransforms(SingleBone);
		}
	}

	FCSPose<FCompactPose>::ConvertComponentPosesToLocalPoses(MoveTemp(CSPose), Output.Pose);
}

void FAnimNode_VRoidPostProcess::GatherDebugData(FNodeDebugData& DebugData)
{
	FString DebugLine = DebugData.GetNodeName(this);
	DebugLine += FString::Printf(TEXT("(Chains: %d, Colliders: %d, RotationOnly: %d)"),
		BoundChains.Num(), BoundColliders.Num(), bRotationOnly ? 1 : 0);
	DebugData.AddDebugItem(DebugLine);
	Source.GatherDebugData(DebugData.BranchFlow(1.f));
}
