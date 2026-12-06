#include "VRoidImportSession.h"
#include "VRoidImporterLog.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Engine/Texture2D.h"
#include "Engine/SkeletalMesh.h"
#include "Animation/Skeleton.h"

void FVRoidImportSession::DecodeImages()
{
	const TArray<FVRMImage>& Source = Build.Model.Images;
	Images.SetNum(Source.Num());
	for (int32 i = 0; i < Source.Num(); ++i)
	{
		if (!VRoidAssetUtils::DecodeImage(Source[i].Data, Images[i]))
		{
			UE_LOG(LogVRoidImporter, Warning, TEXT("Could not decode image '%s' (%s)."), *Source[i].Name, *Source[i].MimeType);
		}
	}
}

const FVRMMaterial& FVRoidImportSession::GetSlotMaterialInfo(int32 SlotIndex) const
{
	const int32 Mat = Build.Slots.IsValidIndex(SlotIndex) ? Build.Slots[SlotIndex].Material : INDEX_NONE;
	return Build.Model.Materials.IsValidIndex(Mat) ? Build.Model.Materials[Mat] : DefaultMaterialInfo;
}

void FVRoidImportSession::InitDefaultParents(UMaterialInterface* Override)
{
	SlotParents.SetNum(Build.Slots.Num());
	SlotGroups.SetNum(Build.Slots.Num());
	for (int32 i = 0; i < Build.Slots.Num(); ++i)
	{
		const FVRMMaterial& Info = GetSlotMaterialInfo(i);
		UMaterialInterface* Parent = Override;
		if (!Parent)
		{
			Parent = Info.bUnlit ? BaseUnlit : (Info.bMToon ? BaseToon : BaseLit);
		}
		SlotParents[i] = Parent ? Parent : BaseToon;
	}
}

bool FVRoidImportSession::BuildPreview(FString& OutError)
{
	PreviewTextures.SetNum(Images.Num());
	for (int32 i = 0; i < Images.Num(); ++i)
	{
		PreviewTextures[i] = VRoidAssetUtils::CreateTransientTexture(Images[i], Build.Model.NormalMapImages.Contains(i));
	}

	GhostMaterial = VRoidAssetUtils::CreatePreviewGhostMaterial();

	PreviewMaterials.SetNum(Build.Slots.Num());
	TArray<UMaterialInterface*> AsInterfaces;
	TArray<int32> AllSlots;
	for (int32 i = 0; i < Build.Slots.Num(); ++i)
	{
		PreviewMaterials[i] = NewObject<UMaterialInstanceConstant>(GetTransientPackage(), NAME_None, RF_Transient);
		UpdatePreviewMaterial(i);
		AsInterfaces.Add(PreviewMaterials[i]);
		AllSlots.Add(i);
	}

	PreviewSkeleton = NewObject<USkeleton>(GetTransientPackage(), NAME_None, RF_Transient);
	PreviewMesh = NewObject<USkeletalMesh>(GetTransientPackage(), NAME_None, RF_Transient);
	// Morph targets are skipped in the preview to keep the dialog responsive.
	return VRoidAssetUtils::BuildSkeletalMesh(PreviewMesh, Build, AllSlots, AsInterfaces, PreviewSkeleton, false, OutError);
}

void FVRoidImportSession::UpdatePreviewMaterial(int32 SlotIndex)
{
	if (!PreviewMaterials.IsValidIndex(SlotIndex) || !PreviewMaterials[SlotIndex])
	{
		return;
	}
	VRoidAssetUtils::ApplyMaterialParameters(PreviewMaterials[SlotIndex], SlotParents[SlotIndex], GetSlotMaterialInfo(SlotIndex),
		[this](int32 Image) -> UTexture* { return PreviewTextures.IsValidIndex(Image) ? PreviewTextures[Image] : nullptr; });
}

TArray<int32> FVRoidImportSession::GetSlotsOfGroup(const FString& Group) const
{
	TArray<int32> Result;
	for (int32 i = 0; i < SlotGroups.Num(); ++i)
	{
		if (SlotGroups[i] == Group)
		{
			Result.Add(i);
		}
	}
	return Result;
}

void FVRoidImportSession::AddReferencedObjects(FReferenceCollector& Collector)
{
	Collector.AddReferencedObject(BaseToon);
	Collector.AddReferencedObject(BaseLit);
	Collector.AddReferencedObject(BaseUnlit);
	Collector.AddReferencedObjects(SlotParents);
	Collector.AddReferencedObject(PreviewSkeleton);
	Collector.AddReferencedObject(PreviewMesh);
	Collector.AddReferencedObjects(PreviewTextures);
	Collector.AddReferencedObjects(PreviewMaterials);
	Collector.AddReferencedObject(GhostMaterial);
}
