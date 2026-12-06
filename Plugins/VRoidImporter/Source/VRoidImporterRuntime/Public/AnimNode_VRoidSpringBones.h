// VRoid Importer - VRM spring bone simulation.
#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimNodeBase.h"
#include "AnimNode_VRoidSpringBones.generated.h"

class UVRoidModelData;

/** Internal simulation data of FAnimNode_VRoidSpringBones (plain C++, not reflected). */
struct FVRoidSpringBoundCollider
{
	int32 Bone = INDEX_NONE;
	FVector Offset = FVector::ZeroVector;
	FVector Tail = FVector::ZeroVector;
	float Radius = 0.f;
	bool bCapsule = false;
};

struct FVRoidSpringWorldCollider
{
	FVector Pos = FVector::ZeroVector;
	FVector Tail = FVector::ZeroVector;
	float Radius = 0.f;
	bool bCapsule = false;
	bool bValid = false;
};

struct FVRoidSpringBoundJoint
{
	int32 Bone = INDEX_NONE;
	int32 Parent = INDEX_NONE;
	FQuat InitLocalRotation = FQuat::Identity;
	FVector BoneAxis = FVector(0, 0, 1);
	float Length = 0.f;
	float HitRadius = 0.f;
	float Stiffness = 1.f;
	float GravityPower = 0.f;
	FVector GravityDir = FVector(0, 0, -1);
	float DragForce = 0.4f;
	// Simulation state (center space when a center bone is used, world space otherwise)
	FVector CurrentTail = FVector::ZeroVector;
	FVector PrevTail = FVector::ZeroVector;
	bool bInitialized = false;
};

struct FVRoidSpringBoundChain
{
	TArray<FVRoidSpringBoundJoint> Joints;
	TArray<int32> Colliders;
	int32 Center = INDEX_NONE;
};

/**
 * VRM 0.x / 1.0 spring bone simulation reproducing UniVRM's algorithm (verlet integration, stiffness,
 * gravity, drag, hit radius, sphere/capsule colliders, center space).
 * Spring and collider data are read from the UVRoidModelData stored on the playing skeletal mesh.
 */
USTRUCT(BlueprintInternalUseOnly)
struct VROIDIMPORTERRUNTIME_API FAnimNode_VRoidSpringBones : public FAnimNode_Base
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Links)
	FPoseLink Source;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spring Bones", meta = (PinShownByDefault))
	bool bEnableSpringBones = true;

	/** Additional force applied to every joint (e.g. wind), metres / s, world axes. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spring Bones", meta = (PinHiddenByDefault))
	FVector ExternalForce = FVector::ZeroVector;

	/** Frame delta time is clamped to this value to keep the simulation stable during hitches. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spring Bones", meta = (PinHiddenByDefault, ClampMin = "0.001"))
	float MaxDeltaTime = 1.f / 20.f;

	/** If the component moves further than this (cm) in one frame the springs are reset (teleport). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spring Bones", meta = (PinHiddenByDefault))
	float TeleportDistance = 500.f;

	/** Optional explicit data. When empty the data stored on the playing skeletal mesh is used. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spring Bones", meta = (PinHiddenByDefault))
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

	/** Snap all springs back to their rest pose on the next evaluation. */
	void ResetSprings() { bResetRequested = true; }

private:
	void Rebind(const FBoneContainer& BoneContainer);
	void SimulateSprings(FPoseContext& Output, float DeltaTime);

	const UVRoidModelData* PendingData = nullptr;
	const UVRoidModelData* ActiveData = nullptr;
	bool bNeedsRebind = true;
	bool bResetRequested = true;
	float AccumulatedDeltaTime = 0.f;
	int32 RootIndex = INDEX_NONE;
	FVector LastComponentLocation = FVector::ZeroVector;
	bool bHasLastComponentLocation = false;

	TArray<FVRoidSpringBoundCollider> BoundColliders;
	TArray<FVRoidSpringWorldCollider> WorldColliders;
	TArray<FVRoidSpringBoundChain> BoundChains;
};
