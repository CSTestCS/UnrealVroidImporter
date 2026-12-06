#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "Engine/EngineTypes.h"
#include "VRoidImporterSettings.generated.h"

class USkeleton;
class USkeletalMesh;
class UMaterialInterface;
class UAnimInstance;

/**
 * Project Settings > Plugins > VRoid Importer.
 * The "Base" section is filled automatically by the first .vrm import. Clear Base Skeleton and Base Mesh to
 * establish a new base on the next import.
 */
UCLASS(config = Editor, defaultconfig, meta = (DisplayName = "VRoid Importer"))
class VROIDIMPORTEREDITOR_API UVRoidImporterSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	/** Folder holding the base assets (base skeleton, base mesh, base materials). */
	UPROPERTY(config, EditAnywhere, Category = "Base", meta = (ContentDir))
	FDirectoryPath BaseAssetFolder;

	/** The base VRoid skeleton. Animations are authored for it; every model (with its own skeleton) can play them. Created by the first import. */
	UPROPERTY(config, EditAnywhere, Category = "Base")
	TSoftObjectPtr<USkeleton> BaseSkeleton;

	/** The base mesh (SK_VRoid_Base). Used as the hidden animation driver of VRoid characters. Created by the first import. */
	UPROPERTY(config, EditAnywhere, Category = "Base")
	TSoftObjectPtr<USkeletalMesh> BaseMesh;

	/**
	 * Anim Blueprint made for the base skeleton (SKEL_VRoid_Base) that generated characters play, e.g. your
	 * locomotion Anim Blueprint. Optional: it can also be set later in each BP_<Model> (Mesh > Anim Class).
	 */
	UPROPERTY(config, EditAnywhere, Category = "Base", meta = (DisplayName = "Base Anim Blueprint"))
	TSoftClassPtr<UAnimInstance> BaseAnimClass;

	UPROPERTY(config, EditAnywhere, Category = "Base|Materials")
	TSoftObjectPtr<UMaterialInterface> BaseToonMaterial;

	UPROPERTY(config, EditAnywhere, Category = "Base|Materials")
	TSoftObjectPtr<UMaterialInterface> BaseLitMaterial;

	UPROPERTY(config, EditAnywhere, Category = "Base|Materials")
	TSoftObjectPtr<UMaterialInterface> BaseUnlitMaterial;

	/** If set, used as the initial parent of every slot (instead of picking Toon/Lit/Unlit from the VRM material). */
	UPROPERTY(config, EditAnywhere, Category = "Base|Materials")
	TSoftObjectPtr<UMaterialInterface> DefaultParentMaterialOverride;

	/** Rename VRM humanoid bones to the standard VRoid names (J_Bip_C_Hips, ...) for consistent naming across models. Matching to the base uses the humanoid map either way. */
	UPROPERTY(config, EditAnywhere, Category = "Import")
	bool bRenameHumanoidBonesToVRoid = true;

	UPROPERTY(config, EditAnywhere, Category = "Import")
	bool bImportMorphTargets = true;

	/** Convert VRM colliders into a kinematic Physics Asset. */
	UPROPERTY(config, EditAnywhere, Category = "Import")
	bool bCreatePhysicsAsset = true;

	/** Create ABP_<Model>_PostProcess (inherit base rotations + spring bones) and assign it as the meshes' Post Process Anim Blueprint. */
	UPROPERTY(config, EditAnywhere, Category = "Import")
	bool bCreatePostProcessAnimBlueprint = true;

	/** Create BP_<Model>: a ready-to-play VRoid Character (hidden animated base + the model + its split parts). */
	UPROPERTY(config, EditAnywhere, Category = "Import")
	bool bCreateCharacterBlueprint = true;

	/** Show the preview / material / grouping dialog. Automated imports never show it. */
	UPROPERTY(config, EditAnywhere, Category = "Import")
	bool bShowImportDialog = true;

	UPROPERTY(config, EditAnywhere, Category = "Import")
	FString TextureSubfolder = TEXT("Textures");

	UPROPERTY(config, EditAnywhere, Category = "Import")
	FString MaterialSubfolder = TEXT("Materials");

	UVRoidImporterSettings();

	FString GetBaseFolder() const;
	void SaveSettings();

	virtual FName GetCategoryName() const override { return TEXT("Plugins"); }
};
