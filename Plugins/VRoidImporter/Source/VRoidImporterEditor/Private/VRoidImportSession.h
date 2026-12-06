// VRoid Importer - state shared by the factory and the import dialog.
#pragma once

#include "CoreMinimal.h"
#include "UObject/GCObject.h"
#include "VRoidImportBuild.h"
#include "VRoidAssetUtils.h"

class UMaterial;
class UMaterialInterface;
class UMaterialInstanceConstant;
class UTexture2D;
class USkeleton;
class USkeletalMesh;

class FVRoidImportSession : public FGCObject
{
public:
	FVRoidImportBuild Build;
	TArray<FVRoidDecodedImage> Images;

	/** Folder of the base assets and whether this import establishes the base (first import). */
	FString BaseFolder;
	bool bEstablishesBase = false;
	FString BaseSkeletonPath;

	UMaterialInterface* BaseToon = nullptr;
	UMaterialInterface* BaseLit = nullptr;
	UMaterialInterface* BaseUnlit = nullptr;

	// ---- User choices (one entry per material slot)
	TArray<UMaterialInterface*> SlotParents;
	/** Empty = main mesh, otherwise the group the slot is split into. */
	TArray<FString> SlotGroups;
	TArray<FString> Groups;

	// ---- Preview objects (transient)
	USkeleton* PreviewSkeleton = nullptr;
	USkeletalMesh* PreviewMesh = nullptr;
	TArray<UTexture2D*> PreviewTextures;
	TArray<UMaterialInstanceConstant*> PreviewMaterials;
	UMaterial* GhostMaterial = nullptr;

	void DecodeImages();
	void InitDefaultParents(UMaterialInterface* Override);
	bool BuildPreview(FString& OutError);
	void UpdatePreviewMaterial(int32 SlotIndex);
	const FVRMMaterial& GetSlotMaterialInfo(int32 SlotIndex) const;

	/** Slots belonging to a group (empty string = main mesh). */
	TArray<int32> GetSlotsOfGroup(const FString& Group) const;

	// FGCObject
	virtual void AddReferencedObjects(FReferenceCollector& Collector) override;
	virtual FString GetReferencerName() const override { return TEXT("FVRoidImportSession"); }

private:
	FVRMMaterial DefaultMaterialInfo;
};
