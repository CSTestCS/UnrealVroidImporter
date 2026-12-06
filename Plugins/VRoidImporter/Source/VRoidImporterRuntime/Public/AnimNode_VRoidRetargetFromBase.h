// VRoid Importer - shares animations of the base VRoid skeleton with models that have their own skeleton.
#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimNodeBase.h"
#include "AnimNode_VRoidRetargetFromBase.generated.h"

class UAnimSequence;
class UVRoidModelData;
class USkeletalMeshComponent;
struct FReferenceSkeleton;

enum class EVRoidRetargetSourceMode : uint8
{
	None,
	Component,
	Sequence
};

/** Bone layout of the retarget source (base mesh or base skeleton). */
struct FVRoidRetargetSourceRig
{
	const UObject* Key = nullptr;
	TArray<FName> Names;
	TArray<int32> Parents;
	TArray<FTransform> RefLocal;
	TArray<FTransform> RefCS;
};

/**
 * Drives a VRoid model (own skeleton, own proportions) with the animation of the base VRoid skeleton.
 *
 * Only rotations are inherited: for every matched bone the base's rotation *relative to its rest pose*
 * (component space) is applied on top of this model's own rest pose. Bone offsets and scales always remain
 * this model's own, so a model with different proportions is never stretched or squashed towards the base.
 * The hips additionally follow the base's hip motion (bobbing, crouching, jumping) scaled by the hip height ratio.
 *
 * Pose source, in order:
 *  1. a skeletal mesh component on the same actor that uses the base skeleton (normally the component this
 *     model is attached to), running any Anim Blueprint / montage made for the base;
 *  2. BaseAnimation, an animation sequence of the base skeleton evaluated directly by this node.
 * Without a source the input pose passes through unchanged.
 */
USTRUCT(BlueprintInternalUseOnly)
struct VROIDIMPORTERRUNTIME_API FAnimNode_VRoidRetargetFromBase : public FAnimNode_Base
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Links)
	FPoseLink Source;

	/** Blend between the input pose (0) and the inherited rotations (1). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Retarget", meta = (PinShownByDefault, ClampMin = "0", ClampMax = "1"))
	float Alpha = 1.f;

	/** Follow a component of the same actor that uses the base skeleton (attach parent first). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Retarget", meta = (PinHiddenByDefault))
	bool bFollowBaseComponent = true;

	/** Apply the base's hip movement, scaled by (this model's hip height / base hip height). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Retarget", meta = (PinHiddenByDefault))
	bool bApplyHipsMotion = true;

	/** Also inherit rotations of non-humanoid bones that exist with the same name in the base (off by default: hair, skirts etc. stay this model's own). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Retarget", meta = (PinHiddenByDefault))
	bool bRetargetMatchingNonHumanoidBones = false;

	/** Animation of the BASE skeleton played directly when no base component is found (also handy for previewing in Persona). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Base Animation", meta = (PinHiddenByDefault))
	UAnimSequence* BaseAnimation = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Base Animation", meta = (PinHiddenByDefault))
	float PlayRate = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Base Animation", meta = (PinHiddenByDefault))
	bool bLoop = true;

	/** Optional explicit data. When empty the data stored on the playing skeletal mesh is used. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Retarget", meta = (PinHiddenByDefault))
	UVRoidModelData* ModelDataOverride = nullptr;

	// FAnimNode_Base interface
	virtual void Initialize_AnyThread(const FAnimationInitializeContext& Context) override;
	virtual void CacheBones_AnyThread(const FAnimationCacheBonesContext& Context) override;
	virtual void Update_AnyThread(const FAnimationUpdateContext& Context) override;
	virtual void Evaluate_AnyThread(FPoseContext& Output) override;
	virtual void GatherDebugData(FNodeDebugData& DebugData) override;
	virtual bool HasPreUpdate() const override { return true; }
	virtual void PreUpdate(const UAnimInstance* InAnimInstance) override;
	// End of FAnimNode_Base interface

	/** Game thread: change the directly played base animation. */
	void SetBaseAnimation(UAnimSequence* InAnimation, bool bInLoop, float InPlayRate, bool bRestart);

private:
	void BuildRig(const FReferenceSkeleton& RefSkeleton, const UObject* Key);
	void Rebind(const FBoneContainer& BoneContainer);
	void EvaluateSequence();

	FVRoidRetargetSourceRig Rig;
	EVRoidRetargetSourceMode Mode = EVRoidRetargetSourceMode::None;
	TWeakObjectPtr<USkeletalMeshComponent> Driver;
	TArray<FTransform> DriverCS;
	const UAnimSequence* ActiveSequence = nullptr;
	float SequenceTime = 0.f;
	TArray<FTransform> SequenceLocal;
	TArray<FTransform> SequenceCS;

	const UVRoidModelData* PendingData = nullptr;
	const UVRoidModelData* ActiveData = nullptr;
	bool bNeedsRebind = true;

	/** Compact pose index -> source rig index (INDEX_NONE if not driven). */
	TArray<int32> ChildToSource;
	TArray<FTransform> ChildRefCS;
	TArray<FTransform> ScratchCS;
	int32 ChildHips = INDEX_NONE;
	int32 SourceHips = INDEX_NONE;
	float HipsScale = 1.f;
	int32 NumMappedBones = 0;
};
