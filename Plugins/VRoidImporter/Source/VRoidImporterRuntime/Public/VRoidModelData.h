// VRoid Importer - runtime data attached to every imported skeletal mesh.
#pragma once

#include "CoreMinimal.h"
#include "Engine/AssetUserData.h"
#include "UObject/SoftObjectPtr.h"
#include "VRoidModelData.generated.h"

class USkeleton;

/** A single VRM collider converted to Unreal space (centimetres, bone local). */
USTRUCT(BlueprintType)
struct VROIDIMPORTERRUNTIME_API FVRoidSpringCollider
{
	GENERATED_BODY()

	/** Bone the collider follows. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Collider")
	FName BoneName;

	/** Centre of the sphere (or start of the capsule) in bone space, cm. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Collider")
	FVector Offset = FVector::ZeroVector;

	/** Radius in cm. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Collider")
	float Radius = 0.f;

	/** True for VRM 1.0 capsule colliders. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Collider")
	bool bCapsule = false;

	/** End of the capsule in bone space, cm (capsules only). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Collider")
	FVector Tail = FVector::ZeroVector;
};

USTRUCT(BlueprintType)
struct VROIDIMPORTERRUNTIME_API FVRoidSpringColliderGroup
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Collider")
	FString Name;

	/** Indices into UVRoidModelData::Colliders. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Collider")
	TArray<int32> Colliders;
};

/**
 * One simulated spring joint. Parameters are kept exactly as authored in the VRM file;
 * only lengths are converted to centimetres and directions to Unreal axes.
 */
USTRUCT(BlueprintType)
struct VROIDIMPORTERRUNTIME_API FVRoidSpringJoint
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spring")
	FName BoneName;

	/** Tail position in the bone's local space at rest (cm). Direction = bone axis, size = bone length. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spring")
	FVector TailOffset = FVector(0, 0, 7.f);

	/** Collision radius of the joint (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spring")
	float HitRadius = 0.f;

	/** VRM stiffness (force returning the bone to its rest direction). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spring")
	float Stiffness = 1.f;

	/** VRM gravity power (metres per second, converted to cm at runtime). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spring")
	float GravityPower = 0.f;

	/** Gravity direction in Unreal component/world axes. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spring")
	FVector GravityDir = FVector(0, 0, -1);

	/** VRM drag force (0..1). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spring")
	float DragForce = 0.4f;
};

/** A spring (VRM 1.0 "spring" or VRM 0.x "bone group"). Joints are updated in order. */
USTRUCT(BlueprintType)
struct VROIDIMPORTERRUNTIME_API FVRoidSpringChain
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spring")
	FString Name;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spring")
	TArray<FVRoidSpringJoint> Joints;

	/** Indices into UVRoidModelData::ColliderGroups. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spring")
	TArray<int32> ColliderGroups;

	/** Optional VRM "center" bone; when set the simulation is done relative to it. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spring")
	FName CenterBone;
};

USTRUCT(BlueprintType)
struct VROIDIMPORTERRUNTIME_API FVRoidExpressionBind
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Expression")
	FName MorphTarget;

	/** 0..1 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Expression")
	float Weight = 1.f;
};

/** VRM blend shape group (0.x) / expression (1.0). */
USTRUCT(BlueprintType)
struct VROIDIMPORTERRUNTIME_API FVRoidExpression
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Expression")
	FName Name;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Expression")
	FString Preset;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Expression")
	bool bIsBinary = false;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Expression")
	TArray<FVRoidExpressionBind> Binds;
};

/**
 * Asset user data stored on every skeletal mesh produced by the VRoid importer.
 * Read at runtime by the "VRoid Retarget From Base" and "VRoid Spring Bones" anim nodes.
 */
UCLASS(BlueprintType)
class VROIDIMPORTERRUNTIME_API UVRoidModelData : public UAssetUserData
{
	GENERATED_BODY()

public:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VRoid")
	FString ModelName;

	/** 0 for VRM 0.x, 1 for VRM 1.0. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VRoid")
	int32 VRMSpecVersion = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VRoid")
	FString Title;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VRoid")
	FString Author;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VRoid")
	FName RootBone;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VRoid")
	FName HipsBone;

	/** VRM humanoid bone name (e.g. "leftUpperArm") -> bone name of this mesh. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VRoid")
	TMap<FName, FName> HumanoidBones;

	/** True for the base VRoid mesh (SK_VRoid_Base) that drives every other model. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Base")
	bool bIsBaseModel = false;

	/** Skeleton the shared animations are made for. Components using it are picked up as the animation driver. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Base")
	TSoftObjectPtr<USkeleton> BaseSkeleton;

	/** VRM humanoid bone name -> bone name in the base skeleton. Used to match bones between the two skeletons. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Base")
	TMap<FName, FName> BaseHumanoidBones;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spring Bones")
	TArray<FVRoidSpringCollider> Colliders;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spring Bones")
	TArray<FVRoidSpringColliderGroup> ColliderGroups;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spring Bones")
	TArray<FVRoidSpringChain> Chains;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Expressions")
	TArray<FVRoidExpression> Expressions;
};
