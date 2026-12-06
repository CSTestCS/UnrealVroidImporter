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
#include "Animation/AnimInstance.h"
#include "Engine/Blueprint.h"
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
	USkeletalMesh* BaseMesh = nullptr;

	// =====================================================================================
	// Phase 1: parse, base materials, convert, build the preview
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

		// The base skeleton / mesh are only created after the dialog is confirmed.
		BaseSkeleton = Settings->BaseSkeleton.LoadSynchronous();
		BaseMesh = Settings->BaseMesh.LoadSynchronous();
		Session->bEstablishesBase = (BaseSkeleton == nullptr);
		if (BaseSkeleton)
		{
			Session->BaseSkeletonPath = BaseSkeleton->GetPathName();
		}

		// Convert: every model keeps its own, untouched bone hierarchy
		Progress.EnterProgressFrame(1.f, LOCTEXT("Converting", "Converting skeleton and geometry"));
		FVRoidBuildOptions Options;
		Options.bRenameHumanoidBones = Settings->bRenameHumanoidBonesToVRoid;
		Options.bImportMorphTargets = Settings->bImportMorphTargets;
		if (!Build.Build(Options, Error))
		{
			return Fail(Error);
		}
		for (const FString& W : Build.Warnings)
		{
			Warn->Logf(ELogVerbosity::Warning, TEXT("%s: %s"), *ModelName, *W);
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
	FScopedSlowTask Progress(6.f, FText::Format(LOCTEXT("Importing", "Importing VRoid model {0}..."), FText::FromString(ModelName)));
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

	// First import: establish the base (SKEL_VRoid_Base + SK_VRoid_Base). The base is the animation target;
	// every model, this one included, gets its own skeleton and inherits the base's rotations at runtime.
	Progress.EnterProgressFrame(1.f, LOCTEXT("EstablishBase", "Checking the VRoid base"));
	if (Session->bEstablishesBase)
	{
		BaseSkeleton = VRoidAssetUtils::FindOrCreateModelSkeleton(BaseFolder, TEXT("SKEL_VRoid_Base"), Build);
		if (!BaseSkeleton)
		{
			return Fail(TEXT("Could not create the base VRoid skeleton."));
		}
		bool bBaseMeshCreated = false;
		BaseMesh = VRoidAssetUtils::FindOrCreateAsset<USkeletalMesh>(BaseFolder, TEXT("SK_VRoid_Base"), bBaseMeshCreated);
		if (!BaseMesh)
		{
			return Fail(TEXT("Could not create the base VRoid mesh."));
		}
		TArray<int32> AllSlots;
		for (int32 i = 0; i < Build.Slots.Num(); ++i)
		{
			AllSlots.Add(i);
		}
		FString Error;
		if (!VRoidAssetUtils::BuildSkeletalMesh(BaseMesh, Build, AllSlots, SlotMaterials, BaseSkeleton, Settings->bImportMorphTargets, Error))
		{
			return Fail(FString::Printf(TEXT("Could not build the base mesh: %s"), *Error));
		}
		BaseMesh->RemoveUserDataOfClass(UVRoidModelData::StaticClass());
		UVRoidModelData* BaseData = Build.CreateModelData(BaseMesh, nullptr);
		BaseData->bIsBaseModel = true;
		BaseData->BaseSkeleton = BaseSkeleton;
		BaseData->BaseHumanoidBones = BaseData->HumanoidBones;
		BaseMesh->AddAssetUserData(BaseData);
		BaseMesh->MarkPackageDirty();
		if (bBaseMeshCreated)
		{
			FAssetRegistryModule::AssetCreated(BaseMesh);
		}
		BaseSkeleton->SetPreviewMesh(BaseMesh);
		BaseSkeleton->MarkPackageDirty();

		Settings->BaseSkeleton = BaseSkeleton;
		Settings->BaseMesh = BaseMesh;
		Settings->SaveSettings();
		VRoidAssetUtils::SaveAssets(TArray<UObject*>{ BaseSkeleton, BaseMesh });
		Session->BaseSkeletonPath = BaseSkeleton->GetPathName();
	}

	// Humanoid bone names of the base, used to match this model's bones to the base's.
	TMap<FName, FName> BaseHumanoidBones;
	if (const UVRoidModelData* BaseData = BaseMesh ? Cast<UVRoidModelData>(BaseMesh->GetAssetUserDataOfClass(UVRoidModelData::StaticClass())) : nullptr)
	{
		BaseHumanoidBones = BaseData->HumanoidBones;

		// VRM 0.x and 1.0 name the thumb joints differently (0.x Proximal/Intermediate = 1.0 Metacarpal/Proximal).
		// Express the base's map in this model's naming so the thumbs are matched too.
		if (BaseData->VRMSpecVersion != Build.Model.SpecVersion)
		{
			const bool bBaseIsVrm0 = BaseData->VRMSpecVersion == 0;
			TMap<FName, FName> Translated;
			for (const TPair<FName, FName>& Pair : BaseHumanoidBones)
			{
				FString Key = Pair.Key.ToString();
				for (const TCHAR* Side : { TEXT("left"), TEXT("right") })
				{
					const FString Prefix = FString(Side) + TEXT("Thumb");
					if (!Key.StartsWith(Prefix, ESearchCase::CaseSensitive))
					{
						continue;
					}
					const FString Joint = Key.Mid(Prefix.Len());
					if (bBaseIsVrm0)
					{
						if (Joint == TEXT("Proximal")) Key = Prefix + TEXT("Metacarpal");
						else if (Joint == TEXT("Intermediate")) Key = Prefix + TEXT("Proximal");
					}
					else
					{
						if (Joint == TEXT("Metacarpal")) Key = Prefix + TEXT("Proximal");
						else if (Joint == TEXT("Proximal")) Key = Prefix + TEXT("Intermediate");
					}
				}
				Translated.Add(FName(*Key), Pair.Value);
			}
			BaseHumanoidBones = MoveTemp(Translated);
		}
	}
	else
	{
		Warn->Logf(ELogVerbosity::Warning, TEXT("%s: the base mesh (Project Settings > VRoid Importer > Base Mesh) is not set; humanoid bones are matched to the base by name."), *ModelName);
	}

	// This model's own skeleton (shared by its split pieces)
	USkeleton* ModelSkeleton = VRoidAssetUtils::FindOrCreateModelSkeleton(TargetFolder, FString::Printf(TEXT("SKEL_%s"), *ModelName), Build);
	if (!ModelSkeleton)
	{
		return Fail(TEXT("Could not create the model's skeleton."));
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

	UAnimBlueprint* PostProcessBlueprint = nullptr;
	if (Settings->bCreatePostProcessAnimBlueprint)
	{
		PostProcessBlueprint = VRoidAssetUtils::GetOrCreatePostProcessAnimBlueprint(TargetFolder,
			FString::Printf(TEXT("ABP_%s_PostProcess"), *ModelName), ModelSkeleton, true);
	}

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
		if (!VRoidAssetUtils::BuildSkeletalMesh(Piece.Mesh, Build, Piece.Slots, SlotMaterials, ModelSkeleton, Settings->bImportMorphTargets, Error))
		{
			return Fail(Error);
		}

		// Spring bones / colliders / expressions for the runtime
		Piece.Mesh->RemoveUserDataOfClass(UVRoidModelData::StaticClass());
		const TSet<int32> RelevantBones = Build.GatherRelevantBones(Piece.Slots);
		UVRoidModelData* Data = Build.CreateModelData(Piece.Mesh, &RelevantBones);
		Data->bIsBaseModel = false;
		Data->BaseSkeleton = BaseSkeleton;
		Data->BaseHumanoidBones = BaseHumanoidBones;
		Piece.Mesh->AddAssetUserData(Data);

PRAGMA_DISABLE_DEPRECATION_WARNINGS
		if (PostProcessBlueprint && PostProcessBlueprint->GeneratedClass)
		{
			Piece.Mesh->PostProcessAnimBlueprint = PostProcessBlueprint->GeneratedClass.Get();
		}
PRAGMA_ENABLE_DEPRECATION_WARNINGS

		Piece.Mesh->MarkPackageDirty();
		if (Piece.bCreated)
		{
			FAssetRegistryModule::AssetCreated(Piece.Mesh);
		}
		BuiltNames.Add(Piece.Mesh->GetName());
	}

	if (!ModelSkeleton->GetPreviewMesh())
	{
		ModelSkeleton->SetPreviewMesh(Pieces[0].Mesh);
	}
	ModelSkeleton->MarkPackageDirty();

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

	// Ready-to-play character: hidden animated base + this model + its split parts
	Progress.EnterProgressFrame(1.f, LOCTEXT("Character", "Creating the character Blueprint"));
	UBlueprint* CharacterBlueprint = nullptr;
	if (Settings->bCreateCharacterBlueprint && BaseMesh)
	{
		USkeletalMesh* MainMesh = nullptr;
		TArray<VRoidAssetUtils::FCharacterPart> Parts;
		for (const FPiece& Piece : Pieces)
		{
			if (Piece.Group.IsEmpty())
			{
				MainMesh = Piece.Mesh;
			}
			else
			{
				VRoidAssetUtils::FCharacterPart Part;
				Part.Group = Piece.Group;
				Part.Mesh = Piece.Mesh;
				Parts.Add(Part);
			}
		}
		if (!MainMesh)
		{
			// Everything was split into groups: the first group becomes the model, the others its parts.
			MainMesh = Parts[0].Mesh;
			Parts.RemoveAt(0);
		}
		CharacterBlueprint = VRoidAssetUtils::GetOrCreateCharacterBlueprint(TargetFolder, FString::Printf(TEXT("BP_%s"), *ModelName),
			BaseMesh, Settings->BaseAnimClass.LoadSynchronous(), MainMesh, Parts, Build.Bounds);
		if (CharacterBlueprint && Settings->BaseAnimClass.IsNull())
		{
			Warn->Logf(ELogVerbosity::Warning, TEXT("%s: no Base Anim Blueprint is set in Project Settings > VRoid Importer, so BP_%s stands in the rest pose. Set one there (or in BP_%s > Mesh > Anim Class)."),
				*ModelName, *ModelName, *ModelName);
		}
	}

	int32 Chains = 0;
	if (const UVRoidModelData* Data = Cast<UVRoidModelData>(Pieces[0].Mesh->GetAssetUserDataOfClass(UVRoidModelData::StaticClass())))
	{
		Chains = Data->Chains.Num();
	}
	FNotificationInfo Info(FText::FromString(FString::Printf(
		TEXT("Imported VRoid model %s: %s, %d material instances, %d textures, %d spring chains%s%s.%s"),
		*ModelName, *FString::Join(BuiltNames, TEXT(", ")), SlotMaterials.Num(), Textures.Num(), Chains,
		PhysicsAsset ? TEXT(", physics asset") : TEXT(""),
		CharacterBlueprint ? *FString::Printf(TEXT(", character BP_%s (drag it into the level)"), *ModelName) : TEXT(""),
		Session->bEstablishesBase ? TEXT("\nThe VRoid base (SKEL_VRoid_Base, SK_VRoid_Base, base materials) was established.") : TEXT(""))));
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
