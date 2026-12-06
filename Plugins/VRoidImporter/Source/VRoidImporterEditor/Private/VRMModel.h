// VRoid Importer - in-memory representation of a .vrm (glTF 2.0 binary + VRM 0.x / 1.0 extensions).
// All values in this file are still in glTF space (right handed, Y up, metres).
#pragma once

#include "CoreMinimal.h"

struct FVRMNode
{
	FString Name;
	int32 Parent = INDEX_NONE;
	TArray<int32> Children;
	FTransform Local = FTransform::Identity;
	FTransform World = FTransform::Identity;
	int32 Mesh = INDEX_NONE;
	int32 Skin = INDEX_NONE;
};

struct FVRMPrimitive
{
	TArray<FVector> Positions;
	TArray<FVector> Normals;
	TArray<FVector2D> UV0;
	TArray<FIntVector4> Joints0;
	TArray<FVector4> Weights0;
	TArray<FIntVector4> Joints1;
	TArray<FVector4> Weights1;
	TArray<uint32> Indices;
	int32 Material = INDEX_NONE;
	TArray<TArray<FVector>> MorphPositions;
	TArray<TArray<FVector>> MorphNormals;
};

struct FVRMMesh
{
	FString Name;
	TArray<FVRMPrimitive> Primitives;
	TArray<FString> TargetNames;
};

struct FVRMSkin
{
	TArray<int32> Joints;
	/** Unreal matrix layout (row vectors), glTF space values. */
	TArray<FMatrix> InverseBindMatrices;
};

struct FVRMImage
{
	FString Name;
	FString MimeType;
	TArray<uint8> Data;
};

enum class EVRMAlphaMode : uint8
{
	Opaque,
	Mask,
	Blend
};

/** Unified material description built from glTF core, KHR_materials_unlit, VRM 0.x MToon and VRMC_materials_mtoon. */
struct FVRMMaterial
{
	FString Name;
	FLinearColor BaseColor = FLinearColor::White;
	int32 BaseColorImage = INDEX_NONE;
	FLinearColor ShadeColor = FLinearColor(0.7f, 0.7f, 0.7f, 1.f);
	int32 ShadeImage = INDEX_NONE;
	int32 NormalImage = INDEX_NONE;
	float NormalScale = 1.f;
	FLinearColor EmissiveColor = FLinearColor::Black;
	int32 EmissiveImage = INDEX_NONE;
	EVRMAlphaMode AlphaMode = EVRMAlphaMode::Opaque;
	float AlphaCutoff = 0.5f;
	bool bDoubleSided = false;
	bool bUnlit = false;
	bool bMToon = false;
	float Metallic = 0.f;
	float Roughness = 0.9f;
};

struct FVRMColliderRaw
{
	int32 Node = INDEX_NONE;
	FVector Offset = FVector::ZeroVector;
	float Radius = 0.f;
	bool bCapsule = false;
	FVector Tail = FVector::ZeroVector;
};

struct FVRMColliderGroupRaw
{
	FString Name;
	TArray<int32> Colliders;
};

struct FVRMJointRaw
{
	int32 Node = INDEX_NONE;
	/** Next node used as the tail; INDEX_NONE means a virtual 7 cm tail (UniVRM behaviour). */
	int32 TailNode = INDEX_NONE;
	float HitRadius = 0.f;
	float Stiffness = 1.f;
	float GravityPower = 0.f;
	FVector GravityDir = FVector(0, -1, 0);
	float DragForce = 0.4f;
};

struct FVRMSpringRaw
{
	FString Name;
	TArray<FVRMJointRaw> Joints;
	TArray<int32> ColliderGroups;
	int32 Center = INDEX_NONE;
};

struct FVRMExpressionRaw
{
	FString Name;
	FString Preset;
	bool bIsBinary = false;
	struct FBind
	{
		int32 Mesh = INDEX_NONE;
		int32 Morph = INDEX_NONE;
		float Weight = 1.f;
	};
	TArray<FBind> Binds;
};

struct FVRMModel
{
	/** 0 = VRM 0.x, 1 = VRM 1.0 */
	int32 SpecVersion = 0;
	FString Title;
	FString Author;
	FString Version;

	TArray<FVRMNode> Nodes;
	TArray<int32> SceneRoots;
	TArray<FVRMMesh> Meshes;
	TArray<FVRMSkin> Skins;
	TArray<FVRMImage> Images;
	TArray<FVRMMaterial> Materials;

	/** Humanoid bone name (VRM naming, e.g. "hips") -> node index. */
	TMap<FString, int32> Humanoid;

	TArray<FVRMColliderRaw> Colliders;
	TArray<FVRMColliderGroupRaw> ColliderGroups;
	TArray<FVRMSpringRaw> Springs;
	TArray<FVRMExpressionRaw> Expressions;

	/** Images referenced as normal maps (imported as linear normal map textures). */
	TSet<int32> NormalMapImages;

	bool LoadFromFile(const FString& Filename, FString& OutError);
	bool LoadFromMemory(const TArray<uint8>& Bytes, FString& OutError);
};
