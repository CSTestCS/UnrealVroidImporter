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
	 */
	bool BuildSkeletalMesh(USkeletalMesh* Mesh, const FVRoidImportBuild& Build, const TArray<int32>& SlotIndices,
		const TArray<UMaterialInterface*>& SlotMaterials, USkeleton* Skeleton, bool bImportMorphTargets, FString& OutError);

	/** Converts the VRM colliders into kinematic sphere / capsule bodies. Returns null if the model has no colliders. */
	UPhysicsAsset* CreatePhysicsAsset(const FString& PackagePath, const FString& AssetName, const FVRoidImportBuild& Build, USkeletalMesh* PreviewMesh);

	/** Creates the shared base skeleton from the bone hierarchy of the first imported model. */
	USkeleton* CreateBaseSkeleton(const FString& PackagePath, const FVRoidImportBuild& Build);

	/** Sets the translation retargeting modes so animations only drive rotations (root: Animation, hips: AnimationScaled). */
	void ConfigureRetargeting(USkeleton* Skeleton, int32 FirstBoneToConfigure, FName RootBone, FName HipsBone);

	/** Creates (or loads) "ABP_VRoid_PostProcess": Input Pose -> VRoid Post Process -> Output Pose. */
	UAnimBlueprint* GetOrCreatePostProcessAnimBlueprint(const FString& PackagePath, USkeleton* Skeleton);

	/** Saves the packages of the given assets to disk. */
	void SaveAssets(const TArray<UObject*>& Assets);
}
