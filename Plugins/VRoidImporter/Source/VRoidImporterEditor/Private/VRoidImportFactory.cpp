#include "VRoidImportFactory.h"
#include "VRoidImportSession.h"
#include "VRoidAssetUtils.h"
#include "VRoidImporterSettings.h"
#include "VRoidImporterLog.h"
#include "SVRoidImportDialog.h"
#include "VRoidModelData.h"

#include "Editor.h"
#include "Subsystems/ImportSubsystem.h"
#include "AssetRegistryModule.h"
#include "ObjectTools.h"
#include "Misc/App.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/ScopedSlowTask.h"
#include "Misc/MessageDialog.h"
#include "Framework/Notifications/NotificationManager.h"
#include "Widgets/Notifications/SNotificationList.h"

#include "Engine/SkeletalMesh.h"
#include "Engine/Texture2D.h"
#include "Animation/Skeleton.h"
#include "Animation/AnimBlueprint.h"
#include "Materials/MaterialInstanceConstant.h"
#include "PhysicsEngine/PhysicsAsset.h"

#define LOCTEXT_NAMESPACE "VRoidImportFactory"

UVRoidImportFactory::UVRoidImportFactory(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	SupportedClass = USkeletalMesh::StaticClass();
	bCreateNew = false;
	bEditorImport = true;
	bText = false;
	Formats.Add(TEXT("vrm;VRM / VRoid character model"));
	ImportPriority = DefaultImportPriority + 10;
}

bool UVRoidImportFactory::FactoryCanImport(const FString& Filename)
{
	return FPaths::GetExtension(Filename).Equals(TEXT("vrm"), ESearchCase::IgnoreCase);
}

UObject* UVRoidImportFactory::FactoryCreateFile(UClass* InClass, UObject* InParent, FName InName, EObjectFlags Flags,
	const FString& Filename, const TCHAR* Parms, FFeedbackContext* Warn, bool& bOutOperationCanceled)
{
	bOutOperationCanceled = false;
	UImportSubsystem* ImportSubsystem = GEditor ? GEditor->GetEditorSubsystem<UImportSubsystem>() : nullptr;
	if (ImportSubsystem)
	{
		ImportSubsystem->BroadcastAssetPreImport(this, InClass, InParent, InName, TEXT("vrm"));
	}

	UObject* Result = ImportVRM(InParent, InName, Flags, Filename, Warn, bOutOperationCanceled);

	if (ImportSubsystem)
	{
		ImportSubsystem->BroadcastAssetPostImport(this, Result);
	}
	return Result;
}

UObject* UVRoidImportFactory::ImportVRM(UObject* InParent, FName InName, EObjectFlags Flags, const FString& Filename,
	FFeedbackContext* Warn, bool& bOutOperationCanceled)
{
	UVRoidImporterSettings* Settings = GetMutableDefault<UVRoidImporterSettings>();
	const bool bInteractive = !IsAutomatedImport() && Settings->bShowImportDialog && !FApp::IsUnattended() && !GIsRunningUnattendedScript;

	auto Fail = [&](const FString& Message) -> UObject*
	{
		Warn->Logf(ELogVerbosity::Error, TEXT("VRoid import of '%s' failed: %s"), *Filename, *Message);
		if (bInteractive)
		{
			FMessageDialog::Open(EAppMsgType::Ok, FText::FromString(FString::Printf(TEXT("VRoid import failed:\n\n%s"), *Message)));
		}
		return nullptr;
	};

	const FString ModelName = ObjectTools::SanitizeObjectName(InName.ToString());
	const FString TargetFolder = FPackageName::GetLongPackagePath(InParent->GetOutermost()->GetName());
	const FString BaseFolder = Settings->GetBaseFolder();
	const FString TextureFolder = Settings->TextureSubfolder.IsEmpty() ? TargetFolder : TargetFolder / Settings->TextureSubfolder;
	const FString MaterialFolder = Settings->MaterialSubfolder.IsEmpty() ? TargetFolder : TargetFolder / Settings->MaterialSubfolder;

	TSharedPtr<FVRoidImportSession> Session = MakeShared<FVRoidImportSession>();
	FVRoidImportBuild& Build = Session->Build;
	Build.ModelName = ModelName;
	Session->BaseFolder = BaseFolder;

	USkeleton* BaseSkeleton = nullptr;
	UAnimBlueprint* PostProcessBlueprint = nullptr;

	// =====================================================================================
	// Phase 1: parse, establish the base if needed, convert, build the preview
	// =====================================================================================
	{
		FScopedSlowTask Progress(5.f, FText::Format(LOCTEXT("Preparing", "Preparing VRoid model {0}..."), FText::FromString(ModelName)));
		Progress.MakeDialog();

		Progress.EnterProgressFrame(1.f, LOCTEXT("Reading", "Reading .vrm file"));
		FString Error;
		if (!Build.Model.LoadFromFile(Filename, Error))
		{
			return Fail(Error);
		}

		// Base materials
		Progress.EnterProgressFrame(1.f, LOCTEXT("Base", "Checking the VRoid base"));
		TArray<UObject*> NewBaseAssets;
		bool bSettingsChanged = false;
		auto EnsureBaseMaterial = [&](TSoftObjectPtr<UMaterialInterface>& Setting, EVRoidBaseMaterial Kind) -> UMaterialInterface*
		{
			UMaterialInterface* Material = Setting.LoadSynchronous();
			if (!Material)
			{
				bool bCreated = false;
				Material = VRoidAssetUtils::GetOrCreateBaseMaterial(BaseFolder / TEXT("Materials"), Kind, bCreated);
				if (bCreated) NewBaseAssets.Add(Material);
				Setting = Material;
				bSettingsChanged = true;
			}
			return Material;
		};
		Session->BaseToon = EnsureBaseMaterial(Settings->BaseToonMaterial, EVRoidBaseMaterial::Toon);
		Session->BaseLit = EnsureBaseMaterial(Settings->BaseLitMaterial, EVRoidBaseMaterial::Lit);
		Session->BaseUnlit = EnsureBaseMaterial(Settings->BaseUnlitMaterial, EVRoidBaseMaterial::Unlit);

		BaseSkeleton = Settings->BaseSkeleton.LoadSynchronous();

		// Convert (made compatible with the base skeleton when one exists)
		Progress.EnterProgressFrame(1.f, LOCTEXT("Converting", "Converting skeleton and geometry"));
		FVRoidBuildOptions Options;
		Options.bRenameHumanoidBones = Settings->bRenameHumanoidBonesToVRoid;
		Options.bImportMorphTargets = Settings->bImportMorphTargets;
		if (!Build.Build(BaseSkeleton, Options, Error))
		{
			return Fail(Error);
		}
		for (const FString& W : Build.Warnings)
		{
			Warn->Logf(ELogVerbosity::Warning, TEXT("%s: %s"), *ModelName, *W);
		}

		// First import: this model's hierarchy becomes the base VRoid skeleton
		if (!BaseSkeleton)
		{
			BaseSkeleton = VRoidAssetUtils::CreateBaseSkeleton(BaseFolder, Build);
			if (!BaseSkeleton)
			{
				return Fail(TEXT("Could not create the base VRoid skeleton."));
			}
			Settings->BaseSkeleton = BaseSkeleton;
			Session->bBaseCreatedByThisImport = true;
			NewBaseAssets.Add(BaseSkeleton);
			bSettingsChanged = true;
		}
		Session->BaseSkeletonPath = BaseSkeleton->GetPathName();

		if (Settings->bAssignPostProcessAnimBlueprint)
		{
			PostProcessBlueprint = Settings->PostProcessAnimBlueprint.LoadSynchronous();
			if (!PostProcessBlueprint)
			{
				PostProcessBlueprint = VRoidAssetUtils::GetOrCreatePostProcessAnimBlueprint(BaseFolder, BaseSkeleton);
				if (PostProcessBlueprint)
				{
					Settings->PostProcessAnimBlueprint = PostProcessBlueprint;
					NewBaseAssets.Add(PostProcessBlueprint);
					bSettingsChanged = true;
				}
			}
		}

		if (bSettingsChanged)
		{
			Settings->SaveSettings();
		}
		if (NewBaseAssets.Num() > 0)
		{
			VRoidAssetUtils::SaveAssets(NewBaseAssets);
		}

		Progress.EnterProgressFrame(1.f, LOCTEXT("Decoding", "Decoding textures"));
		Session->DecodeImages();
		Session->InitDefaultParents(Settings->DefaultParentMaterialOverride.LoadSynchronous());

		Progress.EnterProgressFrame(1.f, LOCTEXT("Preview", "Building preview"));
		if (bInteractive && !Session->BuildPreview(Error))
		{
			return Fail(FString::Printf(TEXT("Could not build the preview mesh: %s"), *Error));
		}
	}

	// =====================================================================================
	// Dialog: preview, parent materials, groups
	// =====================================================================================
	if (bInteractive)
	{
		const bool bConfirmed = SVRoidImportDialog::ShowModal(Session, FString::Printf(TEXT("Import VRoid model - %s"), *ModelName));
		if (!bConfirmed)
		{
			bOutOperationCanceled = true;
			return nullptr;
		}
	}

	// =====================================================================================
	// Phase 2: create the assets
	// =====================================================================================
	FScopedSlowTask Progress(4.f, FText::Format(LOCTEXT("Importing", "Importing VRoid model {0}..."), FText::FromString(ModelName)));
	Progress.MakeDialog();

	// Textures are created lazily, only for images actually used by a material.
	Progress.EnterProgressFrame(1.f, LOCTEXT("Textures", "Creating textures and material instances"));
	TMap<int32, UTexture2D*> Textures;
	auto GetTexture = [&](int32 Image) -> UTexture*
	{
		if (UTexture2D** Found = Textures.Find(Image))
		{
			return *Found;
		}
		UTexture2D* Texture = nullptr;
		if (Session->Images.IsValidIndex(Image) && Session->Images[Image].bValid)
		{
			const FString ImageName = ObjectTools::SanitizeObjectName(Build.Model.Images[Image].Name);
			Texture = VRoidAssetUtils::CreateTextureAsset(TextureFolder, FString::Printf(TEXT("T_%s_%s"), *ImageName, *ModelName),
				Session->Images[Image], Build.Model.NormalMapImages.Contains(Image));
		}
		Textures.Add(Image, Texture);
		return Texture;
	};

	TArray<UMaterialInterface*> SlotMaterials;
	SlotMaterials.SetNum(Build.Slots.Num());
	for (int32 i = 0; i < Build.Slots.Num(); ++i)
	{
		bool bCreated = false;
		const FString AssetName = FString::Printf(TEXT("MI_%s_%s"), *Build.Slots[i].SlotName.ToString(), *ModelName);
		UMaterialInstanceConstant* Instance = VRoidAssetUtils::FindOrCreateAsset<UMaterialInstanceConstant>(MaterialFolder, AssetName, bCreated);
		if (!Instance)
		{
			continue;
		}
		VRoidAssetUtils::ApplyMaterialParameters(Instance, Session->SlotParents[i], Session->GetSlotMaterialInfo(i), GetTexture);
		Instance->MarkPackageDirty();
		if (bCreated)
		{
			FAssetRegistryModule::AssetCreated(Instance);
		}
		SlotMaterials[i] = Instance;
	}

	// Pieces: the main mesh plus one mesh per group
	Progress.EnterProgressFrame(1.f, LOCTEXT("Meshes", "Building skeletal meshes"));
	struct FPiece
	{
		FString Group;
		TArray<int32> Slots;
		USkeletalMesh* Mesh = nullptr;
		bool bCreated = false;
	};
	TArray<FPiece> Pieces;
	{
		FPiece Main;
		Main.Slots = Session->GetSlotsOfGroup(FString());
		if (Main.Slots.Num() > 0) Pieces.Add(Main);
		for (const FString& Group : Session->Groups)
		{
			FPiece Piece;
			Piece.Group = Group;
			Piece.Slots = Session->GetSlotsOfGroup(Group);
			if (Piece.Slots.Num() > 0) Pieces.Add(Piece);
		}
	}
	if (Pieces.Num() == 0)
	{
		return Fail(TEXT("Nothing to import: no material slot is assigned to the main mesh or to a group."));
	}

	const int32 BoneCountBefore = BaseSkeleton->GetReferenceSkeleton().GetRawBoneNum();
	TArray<FString> BuiltNames;
	for (FPiece& Piece : Pieces)
	{
		if (Piece.Group.IsEmpty())
		{
			Piece.Mesh = FindObject<USkeletalMesh>(InParent, *InName.ToString());
			if (!Piece.Mesh)
			{
				Piece.Mesh = NewObject<USkeletalMesh>(InParent, InName, Flags | RF_Public | RF_Standalone | RF_Transactional);
			}
		}
		else
		{
			Piece.Mesh = VRoidAssetUtils::FindOrCreateAsset<USkeletalMesh>(TargetFolder, FString::Printf(TEXT("%s_%s"), *ModelName, *Piece.Group), Piece.bCreated);
		}
		if (!Piece.Mesh)
		{
			return Fail(FString::Printf(TEXT("Could not create the skeletal mesh for '%s'."), Piece.Group.IsEmpty() ? *ModelName : *Piece.Group));
		}

		FString Error;
		if (!VRoidAssetUtils::BuildSkeletalMesh(Piece.Mesh, Build, Piece.Slots, SlotMaterials, BaseSkeleton, Settings->bImportMorphTargets, Error))
		{
			return Fail(Error);
		}

		// Spring bones / colliders / expressions for the runtime
		Piece.Mesh->RemoveUserDataOfClass(UVRoidModelData::StaticClass());
		const TSet<int32> RelevantBones = Build.GatherRelevantBones(Piece.Slots);
		Piece.Mesh->AddAssetUserData(Build.CreateModelData(Piece.Mesh, &RelevantBones));

PRAGMA_DISABLE_DEPRECATION_WARNINGS
		if (PostProcessBlueprint && PostProcessBlueprint->GeneratedClass)
		{
			Piece.Mesh->PostProcessAnimBlueprint = PostProcessBlueprint->GeneratedClass;
		}
PRAGMA_ENABLE_DEPRECATION_WARNINGS

		Piece.Mesh->MarkPackageDirty();
		if (Piece.bCreated)
		{
			FAssetRegistryModule::AssetCreated(Piece.Mesh);
		}
		BuiltNames.Add(Piece.Mesh->GetName());
	}

	// New bones (hair, skirt, accessories ...) only take rotations from animations
	VRoidAssetUtils::ConfigureRetargeting(BaseSkeleton, BoneCountBefore, Build.RootBoneName, Build.HipsBoneName);
	if (!BaseSkeleton->GetPreviewMesh())
	{
		BaseSkeleton->SetPreviewMesh(Pieces[0].Mesh);
	}
	BaseSkeleton->MarkPackageDirty();

	// Colliders -> physics asset
	Progress.EnterProgressFrame(1.f, LOCTEXT("Physics", "Converting colliders"));
	UPhysicsAsset* PhysicsAsset = nullptr;
	if (Settings->bCreatePhysicsAsset)
	{
		PhysicsAsset = VRoidAssetUtils::CreatePhysicsAsset(TargetFolder, FString::Printf(TEXT("PHYS_%s"), *ModelName), Build, Pieces[0].Mesh);
		if (PhysicsAsset)
		{
PRAGMA_DISABLE_DEPRECATION_WARNINGS
			for (FPiece& Piece : Pieces)
			{
				Piece.Mesh->PhysicsAsset = PhysicsAsset;
				Piece.Mesh->MarkPackageDirty();
			}
PRAGMA_ENABLE_DEPRECATION_WARNINGS
		}
	}

	Progress.EnterProgressFrame(1.f);
	int32 Chains = 0;
	if (const UVRoidModelData* Data = Cast<UVRoidModelData>(Pieces[0].Mesh->GetAssetUserDataOfClass(UVRoidModelData::StaticClass())))
	{
		Chains = Data->Chains.Num();
	}
	FNotificationInfo Info(FText::FromString(FString::Printf(
		TEXT("Imported VRoid model %s: %s, %d material instances, %d textures, %d spring chains%s.%s"),
		*ModelName, *FString::Join(BuiltNames, TEXT(", ")), SlotMaterials.Num(), Textures.Num(), Chains,
		PhysicsAsset ? TEXT(", physics asset") : TEXT(""),
		Session->bBaseCreatedByThisImport ? TEXT("\nThe VRoid base (skeleton, materials, post-process Anim Blueprint) was established.") : TEXT(""))));
	Info.ExpireDuration = 6.f;
	Info.bUseLargeFont = false;
	FSlateNotificationManager::Get().AddNotification(Info);

	// The factory must return an object living in InParent when possible.
	for (const FPiece& Piece : Pieces)
	{
		if (Piece.Group.IsEmpty())
		{
			return Piece.Mesh;
		}
	}
	return Pieces[0].Mesh;
}

#undef LOCTEXT_NAMESPACE
