// VRoid Importer - asset creation helpers.
#pragma once

#include "CoreMinimal.h"
#include "VRMModel.h"
#include "Templates/Casts.h"

class FVRoidImportBuild;
class UMaterial;
class UMaterialInterface;
class UMaterialInstanceConstant;
class UTexture;
class UTexture2D;
class USkeleton;
class USkeletalMesh;
class UPhysicsAsset;
class UAnimBlueprint;
class UAnimInstance;
class UBlueprint;

struct FVRoidDecodedImage
{
	int32 Width = 0;
	int32 Height = 0;
	TArray<uint8> BGRA;
	bool bHasAlpha = false;
	bool bValid = false;
};

enum class EVRoidBaseMaterial : uint8
{
	Toon,
	Lit,
	Unlit
};

namespace VRoidAssetUtils
{
	/** Decodes PNG / JPEG image bytes to BGRA8. */
	bool DecodeImage(const TArray<uint8>& Bytes, FVRoidDecodedImage& Out);

	/**
	 * Finds an asset or creates a new one in PackagePath/AssetName.
	 * Existing assets of the same class are returned (and then rebuilt in place, keeping references).
	 */
	UObject* FindOrCreateAsset(UClass* Class, const FString& PackagePath, const FString& AssetName, bool& bOutCreated);

	template <typename T>
	T* FindOrCreateAsset(const FString& PackagePath, const FString& AssetName, bool& bOutCreated)
	{
		return Cast<T>(FindOrCreateAsset(T::StaticClass(), PackagePath, AssetName, bOutCreated));
	}

	/** Persistent, compressed texture asset. */
	UTexture2D* CreateTextureAsset(const FString& PackagePath, const FString& AssetName, const FVRoidDecodedImage& Image, bool bNormalMap);

	/** Uncompressed transient texture used by the import preview. */
	UTexture2D* CreateTransientTexture(const FVRoidDecodedImage& Image, bool bNormalMap);

	/** Creates (or loads) one of the base parent materials. */
	UMaterial* GetOrCreateBaseMaterial(const FString& PackagePath, EVRoidBaseMaterial Kind, bool& bOutCreated);

	/** Material used in the preview to ghost slots that are not part of the previewed group. */
	UMaterial* CreatePreviewGhostMaterial();

	/** Writes all VRM material values to a material instance using the plugin's parameter naming convention. */
	void ApplyMaterialParameters(UMaterialInstanceConstant* Instance, UMaterialInterface* Parent, const FVRMMaterial& Material,
		TFunctionRef<UTexture*(int32 /*ImageIndex*/)> GetTexture);

	/**
	 * Builds a skeletal mesh (LOD0) containing only the given material slots.
	 * Merges the bones into Skeleton (which may be empty: it is then initialised from this mesh).
	 * Several pieces (groups) of the same model share that model's skeleton.
	 */
	bool BuildSkeletalMesh(USkeletalMesh* Mesh, const FVRoidImportBuild& Build, const TArray<int32>& SlotIndices,
		const TArray<UMaterialInterface*>& SlotMaterials, USkeleton* Skeleton, bool bImportMorphTargets, FString& OutError);

	/** Converts the VRM colliders into kinematic sphere / capsule bodies. Returns null if the model has no colliders. */
	UPhysicsAsset* CreatePhysicsAsset(const FString& PackagePath, const FString& AssetName, const FVRoidImportBuild& Build, USkeletalMesh* PreviewMesh);

	/**
	 * Returns the skeleton for a model: an existing, compatible skeleton named BaseName (reimport) or a new one.
	 * If an incompatible asset already uses that name, BaseName_2, BaseName_3... is used instead.
	 */
	USkeleton* FindOrCreateModelSkeleton(const FString& PackagePath, const FString& BaseName, const FVRoidImportBuild& Build);

	/**
	 * Creates (or loads) a post-process Anim Blueprint for Skeleton:
	 * Input Pose -> [VRoid Retarget From Base] -> VRoid Spring Bones -> Output Pose.
	 */
	UAnimBlueprint* GetOrCreatePostProcessAnimBlueprint(const FString& PackagePath, const FString& Name, USkeleton* Skeleton, bool bRetargetFromBase);

	/** A split part of a model placed in the character Blueprint. */
	struct FCharacterPart
	{
		FString Group;
		USkeletalMesh* Mesh = nullptr;
	};

	/**
	 * Creates (or updates) BP_<Model>, a Blueprint of AVRoidCharacter:
	 * Mesh = BaseMesh playing BaseAnimClass (hidden driver), VRoidModel = ModelMesh, one component per part.
	 * The capsule and mesh offset are fitted to ModelBounds (Unreal space, feet at Z = 0).
	 * Existing Blueprints keep their other settings and components.
	 */
	UBlueprint* GetOrCreateCharacterBlueprint(const FString& PackagePath, const FString& Name, USkeletalMesh* BaseMesh,
		UClass* BaseAnimClass, USkeletalMesh* ModelMesh, const TArray<FCharacterPart>& Parts, const FBox& ModelBounds);

	/** Saves the packages of the given assets to disk. */
	void SaveAssets(const TArray<UObject*>& Assets);
}
