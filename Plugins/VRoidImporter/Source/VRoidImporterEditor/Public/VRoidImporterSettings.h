#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "Engine/EngineTypes.h"
#include "VRoidImporterSettings.generated.h"

class USkeleton;
class UAnimBlueprint;
class UMaterialInterface;

/**
 * Project Settings > Plugins > VRoid Importer.
 * The "Base" section is filled automatically by the first .vrm import. Clear Base Skeleton to
 * establish a new base on the next import.
 */
UCLASS(config = Editor, defaultconfig, meta = (DisplayName = "VRoid Importer"))
class VROIDIMPORTEREDITOR_API UVRoidImporterSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	/** Folder holding the shared base assets (skeleton, base materials, post-process Anim Blueprint). */
	UPROPERTY(config, EditAnywhere, Category = "Base", meta = (ContentDir))
	FDirectoryPath BaseAssetFolder;

	/** Skeleton shared by every imported VRoid model. Created by the first import. */
	UPROPERTY(config, EditAnywhere, Category = "Base")
	TSoftObjectPtr<USkeleton> BaseSkeleton;

	/** Post-process Anim Blueprint (spring bones + rotation-only retargeting) assigned to every imported mesh. */
	UPROPERTY(config, EditAnywhere, Category = "Base")
	TSoftObjectPtr<UAnimBlueprint> PostProcessAnimBlueprint;

	UPROPERTY(config, EditAnywhere, Category = "Base|Materials")
	TSoftObjectPtr<UMaterialInterface> BaseToonMaterial;

	UPROPERTY(config, EditAnywhere, Category = "Base|Materials")
	TSoftObjectPtr<UMaterialInterface> BaseLitMaterial;

	UPROPERTY(config, EditAnywhere, Category = "Base|Materials")
	TSoftObjectPtr<UMaterialInterface> BaseUnlitMaterial;

	/** If set, used as the initial parent of every slot (instead of picking Toon/Lit/Unlit from the VRM material). */
	UPROPERTY(config, EditAnywhere, Category = "Base|Materials")
	TSoftObjectPtr<UMaterialInterface> DefaultParentMaterialOverride;

	/** Rename VRM humanoid bones to the standard VRoid names (J_Bip_C_Hips, ...) so non-VRoid VRMs share the base bones. */
	UPROPERTY(config, EditAnywhere, Category = "Import")
	bool bRenameHumanoidBonesToVRoid = true;

	UPROPERTY(config, EditAnywhere, Category = "Import")
	bool bImportMorphTargets = true;

	/** Convert VRM colliders into a kinematic Physics Asset. */
	UPROPERTY(config, EditAnywhere, Category = "Import")
	bool bCreatePhysicsAsset = true;

	/** Assign ABP_VRoid_PostProcess as the mesh's Post Process Anim Blueprint (spring bones work without any setup). */
	UPROPERTY(config, EditAnywhere, Category = "Import")
	bool bAssignPostProcessAnimBlueprint = true;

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
