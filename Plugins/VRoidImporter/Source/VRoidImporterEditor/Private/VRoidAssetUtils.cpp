#include "VRoidAssetUtils.h"
#include "VRoidImportBuild.h"
#include "VRoidImporterLog.h"
#include "AnimGraphNode_VRoidRetargetFromBase.h"
#include "AnimGraphNode_VRoidSpringBones.h"

#include "AssetRegistryModule.h"
#include "ObjectTools.h"
#include "FileHelpers.h"
#include "Misc/PackageName.h"
#include "Modules/ModuleManager.h"
#include "UObject/Package.h"

#include "IImageWrapper.h"
#include "IImageWrapperModule.h"

#include "Engine/Texture2D.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Materials/MaterialExpressionTextureSampleParameter2D.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionMultiply.h"
#include "Materials/MaterialExpressionAdd.h"
#include "Materials/MaterialExpressionLinearInterpolate.h"
#include "Materials/MaterialExpressionConstant.h"
#include "Materials/MaterialExpressionConstant3Vector.h"

#include "Engine/SkeletalMesh.h"
#include "Animation/Skeleton.h"
#include "Animation/MorphTarget.h"
#include "Rendering/SkeletalMeshModel.h"
#include "Rendering/SkeletalMeshLODModel.h"
#include "MeshUtilities.h"

#include "PhysicsEngine/PhysicsAsset.h"
#include "PhysicsEngine/SkeletalBodySetup.h"

#include "Animation/AnimBlueprint.h"
#include "Animation/AnimBlueprintGeneratedClass.h"
#include "Animation/AnimInstance.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "EdGraph/EdGraph.h"
#include "EdGraphSchema_K2.h"
#include "AnimationGraphSchema.h"
#include "AnimGraphNode_Root.h"
#include "AnimGraphNode_LinkedInputPose.h"

#include "VRoidCharacter.h"
#include "Engine/Blueprint.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "Engine/SimpleConstructionScript.h"
#include "Engine/SCS_Node.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"

DEFINE_LOG_CATEGORY(LogVRoidImporter);

namespace
{
	template <typename T>
	T* NewExpression(UMaterial* Material, int32 X, int32 Y)
	{
		T* Expression = NewObject<T>(Material, NAME_None, RF_Transactional);
		Expression->Material = Material;
		Expression->MaterialExpressionEditorX = X;
		Expression->MaterialExpressionEditorY = Y;
		Material->Expressions.Add(Expression);
		return Expression;
	}

	UMaterialExpressionTextureSampleParameter2D* TextureParam(UMaterial* M, const TCHAR* Name, UTexture* Default, EMaterialSamplerType Sampler, int32 X, int32 Y)
	{
		auto* E = NewExpression<UMaterialExpressionTextureSampleParameter2D>(M, X, Y);
		E->ParameterName = Name;
		E->Texture = Default;
		E->SamplerType = Sampler;
		E->Group = TEXT("Textures");
		return E;
	}

	UMaterialExpressionVectorParameter* VectorParam(UMaterial* M, const TCHAR* Name, const FLinearColor& Default, int32 X, int32 Y)
	{
		auto* E = NewExpression<UMaterialExpressionVectorParameter>(M, X, Y);
		E->ParameterName = Name;
		E->DefaultValue = Default;
		E->Group = TEXT("Colors");
		return E;
	}

	UMaterialExpressionScalarParameter* ScalarParam(UMaterial* M, const TCHAR* Name, float Default, int32 X, int32 Y)
	{
		auto* E = NewExpression<UMaterialExpressionScalarParameter>(M, X, Y);
		E->ParameterName = Name;
		E->DefaultValue = Default;
		E->Group = TEXT("Scalars");
		return E;
	}

	// Output indices of texture samples and vector parameters: 0 = RGB, 4 = A
	constexpr int32 OutRGB = 0;
	constexpr int32 OutA = 4;

	UMaterialExpression* Multiply(UMaterial* M, UMaterialExpression* A, int32 OutA_, UMaterialExpression* B, int32 OutB_, int32 X, int32 Y)
	{
		auto* E = NewExpression<UMaterialExpressionMultiply>(M, X, Y);
		A->ConnectExpression(&E->A, OutA_);
		B->ConnectExpression(&E->B, OutB_);
		return E;
	}

	UMaterialExpression* Add(UMaterial* M, UMaterialExpression* A, UMaterialExpression* B, int32 X, int32 Y)
	{
		auto* E = NewExpression<UMaterialExpressionAdd>(M, X, Y);
		A->ConnectExpression(&E->A, 0);
		B->ConnectExpression(&E->B, 0);
		return E;
	}

	UTexture* EngineTexture(const TCHAR* Path)
	{
		return LoadObject<UTexture>(nullptr, Path);
	}

	UEdGraphPin* FindPosePin(UEdGraphNode* Node, EEdGraphPinDirection Direction)
	{
		if (!Node) return nullptr;
		for (UEdGraphPin* Pin : Node->Pins)
		{
			if (Pin && Pin->Direction == Direction && UAnimationGraphSchema::IsPosePin(Pin->PinType))
			{
				return Pin;
			}
		}
		return nullptr;
	}
}

bool VRoidAssetUtils::DecodeImage(const TArray<uint8>& Bytes, FVRoidDecodedImage& Out)
{
	Out = FVRoidDecodedImage();
	if (Bytes.Num() == 0)
	{
		return false;
	}
	IImageWrapperModule& Module = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
	const EImageFormat Format = Module.DetectImageFormat(Bytes.GetData(), Bytes.Num());
	if (Format == EImageFormat::Invalid)
	{
		return false;
	}
	TSharedPtr<IImageWrapper> Wrapper = Module.CreateImageWrapper(Format);
	if (!Wrapper.IsValid() || !Wrapper->SetCompressed(Bytes.GetData(), Bytes.Num()))
	{
		return false;
	}
	TArray<uint8> Raw;
	if (!Wrapper->GetRaw(ERGBFormat::BGRA, 8, Raw))
	{
		return false;
	}
	Out.Width = (int32)Wrapper->GetWidth();
	Out.Height = (int32)Wrapper->GetHeight();
	if (Out.Width <= 0 || Out.Height <= 0 || Raw.Num() < Out.Width * Out.Height * 4)
	{
		return false;
	}
	Out.BGRA = MoveTemp(Raw);
	for (int32 i = 3; i < Out.BGRA.Num(); i += 4)
	{
		if (Out.BGRA[i] < 255)
		{
			Out.bHasAlpha = true;
			break;
		}
	}
	Out.bValid = true;
	return true;
}

UObject* VRoidAssetUtils::FindOrCreateAsset(UClass* Class, const FString& PackagePath, const FString& InAssetName, bool& bOutCreated)
{
	bOutCreated = false;
	FString AssetName = ObjectTools::SanitizeObjectName(InAssetName);
	if (AssetName.IsEmpty())
	{
		AssetName = TEXT("Asset");
	}

	for (int32 Attempt = 0; Attempt < 100; ++Attempt)
	{
		const FString Name = Attempt == 0 ? AssetName : FString::Printf(TEXT("%s_%d"), *AssetName, Attempt);
		const FString PackageName = PackagePath / Name;

		UPackage* Package = FindPackage(nullptr, *PackageName);
		if (!Package && FPackageName::DoesPackageExist(PackageName))
		{
			Package = LoadPackage(nullptr, *PackageName, LOAD_None);
		}
		if (Package)
		{
			Package->FullyLoad();
			if (UObject* Existing = StaticFindObject(UObject::StaticClass(), Package, *Name))
			{
				if (Existing->IsA(Class))
				{
					return Existing;
				}
				continue; // name taken by another asset type
			}
		}
		else
		{
			Package = CreatePackage(*PackageName);
		}

		bOutCreated = true;
		return NewObject<UObject>(Package, Class, *Name, RF_Public | RF_Standalone | RF_Transactional);
	}
	return nullptr;
}

UTexture2D* VRoidAssetUtils::CreateTextureAsset(const FString& PackagePath, const FString& AssetName, const FVRoidDecodedImage& Image, bool bNormalMap)
{
	if (!Image.bValid)
	{
		return nullptr;
	}
	bool bCreated = false;
	UTexture2D* Texture = FindOrCreateAsset<UTexture2D>(PackagePath, AssetName, bCreated);
	if (!Texture)
	{
		return nullptr;
	}

	Texture->PreEditChange(nullptr);
	Texture->Source.Init(Image.Width, Image.Height, 1, 1, TSF_BGRA8, Image.BGRA.GetData());
	if (bNormalMap)
	{
		Texture->SRGB = false;
		Texture->CompressionSettings = TC_Normalmap;
		Texture->LODGroup = TEXTUREGROUP_CharacterNormalMap;
		Texture->bFlipGreenChannel = true; // glTF normal maps are OpenGL (+Y), Unreal expects DirectX (-Y)
	}
	else
	{
		Texture->SRGB = true;
		Texture->CompressionSettings = TC_Default;
		Texture->LODGroup = TEXTUREGROUP_Character;
		Texture->bFlipGreenChannel = false;
	}
	Texture->CompressionNoAlpha = !Image.bHasAlpha;
	Texture->MipGenSettings = TMGS_FromTextureGroup;
	Texture->PostEditChange();
	Texture->MarkPackageDirty();

	if (bCreated)
	{
		FAssetRegistryModule::AssetCreated(Texture);
	}
	return Texture;
}

UTexture2D* VRoidAssetUtils::CreateTransientTexture(const FVRoidDecodedImage& Image, bool bNormalMap)
{
	if (!Image.bValid)
	{
		return nullptr;
	}
	UTexture2D* Texture = UTexture2D::CreateTransient(Image.Width, Image.Height, PF_B8G8R8A8);
	if (!Texture)
	{
		return nullptr;
	}
	Texture->SRGB = !bNormalMap;
	Texture->CompressionSettings = bNormalMap ? TC_Normalmap : TC_Default;

PRAGMA_DISABLE_DEPRECATION_WARNINGS
	FTexture2DMipMap& Mip = Texture->PlatformData->Mips[0];
PRAGMA_ENABLE_DEPRECATION_WARNINGS
	uint8* Dest = static_cast<uint8*>(Mip.BulkData.Lock(LOCK_READ_WRITE));
	FMemory::Memcpy(Dest, Image.BGRA.GetData(), (SIZE_T)Image.Width * Image.Height * 4);
	if (bNormalMap)
	{
		for (int32 i = 1; i < Image.Width * Image.Height * 4; i += 4)
		{
			Dest[i] = 255 - Dest[i];
		}
	}
	Mip.BulkData.Unlock();
	Texture->UpdateResource();
	return Texture;
}

UMaterial* VRoidAssetUtils::GetOrCreateBaseMaterial(const FString& PackagePath, EVRoidBaseMaterial Kind, bool& bOutCreated)
{
	const TCHAR* Name = Kind == EVRoidBaseMaterial::Toon ? TEXT("M_VRoid_Toon") : (Kind == EVRoidBaseMaterial::Lit ? TEXT("M_VRoid_Lit") : TEXT("M_VRoid_Unlit"));
	UMaterial* Material = FindOrCreateAsset<UMaterial>(PackagePath, Name, bOutCreated);
	if (!Material || !bOutCreated)
	{
		return Material; // existing base material: keep user customisations
	}

	UTexture* White = EngineTexture(TEXT("/Engine/EngineResources/WhiteSquareTexture.WhiteSquareTexture"));
	UTexture* FlatNormal = EngineTexture(TEXT("/Engine/EngineMaterials/DefaultNormal.DefaultNormal"));

	// Base color * tint, alpha
	auto* BaseTex = TextureParam(Material, TEXT("BaseColorTexture"), White, SAMPLERTYPE_Color, -1200, -400);
	auto* BaseCol = VectorParam(Material, TEXT("BaseColor"), FLinearColor::White, -1200, -140);
	UMaterialExpression* BaseRGB = Multiply(Material, BaseTex, OutRGB, BaseCol, OutRGB, -850, -380);
	UMaterialExpression* Alpha = Multiply(Material, BaseTex, OutA, BaseCol, OutA, -850, -200);

	// Emissive
	auto* EmTex = TextureParam(Material, TEXT("EmissiveTexture"), White, SAMPLERTYPE_Color, -1200, 600);
	auto* EmCol = VectorParam(Material, TEXT("EmissiveColor"), FLinearColor::Black, -1200, 860);
	UMaterialExpression* EmissiveRGB = Multiply(Material, EmTex, OutRGB, EmCol, OutRGB, -850, 650);

	Alpha->ConnectExpression(&Material->Opacity, 0);
	Alpha->ConnectExpression(&Material->OpacityMask, 0);

	if (Kind == EVRoidBaseMaterial::Unlit)
	{
		Material->SetShadingModel(MSM_Unlit);
		UMaterialExpression* Sum = Add(Material, BaseRGB, EmissiveRGB, -500, 100);
		Sum->ConnectExpression(&Material->EmissiveColor, 0);
	}
	else
	{
		Material->SetShadingModel(MSM_DefaultLit);
		BaseRGB->ConnectExpression(&Material->BaseColor, 0);

		// Normal map with strength
		auto* NormalTex = TextureParam(Material, TEXT("NormalTexture"), FlatNormal, SAMPLERTYPE_Normal, -1200, 100);
		auto* NormalStrength = ScalarParam(Material, TEXT("NormalStrength"), 1.f, -1200, 360);
		auto* Flat = NewExpression<UMaterialExpressionConstant3Vector>(Material, -1000, 20);
		Flat->Constant = FLinearColor(0.f, 0.f, 1.f);
		auto* NormalLerp = NewExpression<UMaterialExpressionLinearInterpolate>(Material, -850, 150);
		Flat->ConnectExpression(&NormalLerp->A, 0);
		NormalTex->ConnectExpression(&NormalLerp->B, OutRGB);
		NormalStrength->ConnectExpression(&NormalLerp->Alpha, 0);
		NormalLerp->ConnectExpression(&Material->Normal, 0);

		const bool bToon = Kind == EVRoidBaseMaterial::Toon;
		ScalarParam(Material, TEXT("Metallic"), 0.f, -500, 300)->ConnectExpression(&Material->Metallic, 0);
		ScalarParam(Material, TEXT("Specular"), bToon ? 0.1f : 0.35f, -500, 380)->ConnectExpression(&Material->Specular, 0);
		ScalarParam(Material, TEXT("Roughness"), bToon ? 1.f : 0.8f, -500, 460)->ConnectExpression(&Material->Roughness, 0);

		if (bToon)
		{
			// MToon approximation: the shade colour lifts the dark side towards the authored shade tone.
			auto* ShadeTex = TextureParam(Material, TEXT("ShadeTexture"), White, SAMPLERTYPE_Color, -1200, 1100);
			auto* ShadeCol = VectorParam(Material, TEXT("ShadeColor"), FLinearColor(0.7f, 0.7f, 0.7f), -1200, 1360);
			auto* ShadeLift = ScalarParam(Material, TEXT("ShadeLift"), 0.3f, -1000, 1450);
			UMaterialExpression* Shade = Multiply(Material, ShadeTex, OutRGB, ShadeCol, OutRGB, -850, 1150);
			UMaterialExpression* Lifted = Multiply(Material, Shade, 0, ShadeLift, 0, -650, 1150);
			UMaterialExpression* Sum = Add(Material, EmissiveRGB, Lifted, -450, 800);
			Sum->ConnectExpression(&Material->EmissiveColor, 0);
		}
		else
		{
			EmissiveRGB->ConnectExpression(&Material->EmissiveColor, 0);
		}
	}

	Material->BlendMode = BLEND_Opaque;
	Material->OpacityMaskClipValue = 0.5f;
	Material->TwoSided = false;
	Material->bUsedWithSkeletalMesh = true;
	Material->bUsedWithMorphTargets = true;

	Material->PreEditChange(nullptr);
	Material->PostEditChange();
	Material->MarkPackageDirty();
	FAssetRegistryModule::AssetCreated(Material);
	return Material;
}

UMaterial* VRoidAssetUtils::CreatePreviewGhostMaterial()
{
	UMaterial* Material = NewObject<UMaterial>(GetTransientPackage(), NAME_None, RF_Transient);
	auto* Color = NewExpression<UMaterialExpressionConstant3Vector>(Material, -400, 0);
	Color->Constant = FLinearColor(0.25f, 0.55f, 1.f);
	auto* Opacity = NewExpression<UMaterialExpressionConstant>(Material, -400, 200);
	Opacity->R = 0.12f;
	Color->ConnectExpression(&Material->EmissiveColor, 0);
	Opacity->ConnectExpression(&Material->Opacity, 0);
	Material->SetShadingModel(MSM_Unlit);
	Material->BlendMode = BLEND_Translucent;
	Material->TwoSided = true;
	Material->bUsedWithSkeletalMesh = true;
	Material->bUsedWithMorphTargets = true;
	Material->PreEditChange(nullptr);
	Material->PostEditChange();
	return Material;
}

void VRoidAssetUtils::ApplyMaterialParameters(UMaterialInstanceConstant* Instance, UMaterialInterface* Parent, const FVRMMaterial& Mat,
	TFunctionRef<UTexture*(int32)> GetTexture)
{
	if (!Instance)
	{
		return;
	}
	Instance->PreEditChange(nullptr);
	Instance->SetParentEditorOnly(Parent);
	Instance->ClearParameterValuesEditorOnly();

	auto SetVector = [Instance](const TCHAR* Name, const FLinearColor& Value)
	{
		Instance->SetVectorParameterValueEditorOnly(FMaterialParameterInfo(Name), Value);
	};
	auto SetScalar = [Instance](const TCHAR* Name, float Value)
	{
		Instance->SetScalarParameterValueEditorOnly(FMaterialParameterInfo(Name), Value);
	};
	auto SetTexture = [Instance, &GetTexture](const TCHAR* Name, int32 Image)
	{
		if (Image == INDEX_NONE) return;
		if (UTexture* Texture = GetTexture(Image))
		{
			Instance->SetTextureParameterValueEditorOnly(FMaterialParameterInfo(Name), Texture);
		}
	};

	SetVector(TEXT("BaseColor"), Mat.BaseColor);
	SetTexture(TEXT("BaseColorTexture"), Mat.BaseColorImage);
	SetVector(TEXT("ShadeColor"), Mat.ShadeColor);
	SetTexture(TEXT("ShadeTexture"), Mat.ShadeImage != INDEX_NONE ? Mat.ShadeImage : Mat.BaseColorImage);
	SetTexture(TEXT("NormalTexture"), Mat.NormalImage);
	SetScalar(TEXT("NormalStrength"), Mat.NormalImage != INDEX_NONE ? Mat.NormalScale : 0.f);
	SetVector(TEXT("EmissiveColor"), Mat.EmissiveColor);
	SetTexture(TEXT("EmissiveTexture"), Mat.EmissiveImage);
	SetScalar(TEXT("AlphaCutoff"), Mat.AlphaCutoff);

	FMaterialInstanceBasePropertyOverrides& Overrides = Instance->BasePropertyOverrides;
	Overrides = FMaterialInstanceBasePropertyOverrides();
	if (Mat.AlphaMode == EVRMAlphaMode::Mask)
	{
		Overrides.bOverride_BlendMode = true;
		Overrides.BlendMode = BLEND_Masked;
		Overrides.bOverride_OpacityMaskClipValue = true;
		Overrides.OpacityMaskClipValue = Mat.AlphaCutoff;
	}
	else if (Mat.AlphaMode == EVRMAlphaMode::Blend)
	{
		Overrides.bOverride_BlendMode = true;
		Overrides.BlendMode = BLEND_Translucent;
	}
	if (Mat.bDoubleSided)
	{
		Overrides.bOverride_TwoSided = true;
		Overrides.TwoSided = true;
	}

	Instance->PostEditChange();
}

bool VRoidAssetUtils::BuildSkeletalMesh(USkeletalMesh* Mesh, const FVRoidImportBuild& Build, const TArray<int32>& SlotIndices,
	const TArray<UMaterialInterface*>& SlotMaterials, USkeleton* Skeleton, bool bImportMorphTargets, FString& OutError)
{
	if (!Mesh || !Skeleton)
	{
		OutError = TEXT("Invalid mesh or skeleton.");
		return false;
	}

	// Faces of the selected slots, remapped to the mesh's own material indices
	TArray<int32> GlobalToLocal;
	GlobalToLocal.Init(INDEX_NONE, Build.Slots.Num());
	for (int32 i = 0; i < SlotIndices.Num(); ++i)
	{
		if (GlobalToLocal.IsValidIndex(SlotIndices[i])) GlobalToLocal[SlotIndices[i]] = i;
	}
	TArray<SkeletalMeshImportData::FMeshFace> Faces;
	Faces.Reserve(Build.Faces.Num());
	FBox Bounds(ForceInit);
	for (const SkeletalMeshImportData::FMeshFace& Face : Build.Faces)
	{
		const int32 Local = GlobalToLocal.IsValidIndex(Face.MeshMaterialIndex) ? GlobalToLocal[Face.MeshMaterialIndex] : INDEX_NONE;
		if (Local == INDEX_NONE) continue;
		SkeletalMeshImportData::FMeshFace Copy = Face;
		Copy.MeshMaterialIndex = (uint16)Local;
		Faces.Add(Copy);
		for (int32 k = 0; k < 3; ++k)
		{
			Bounds += Build.Points[Build.Wedges[Face.iWedge[k]].iVertex];
		}
	}
	if (Faces.Num() == 0)
	{
		OutError = TEXT("No triangles use the selected material slots.");
		return false;
	}

	Mesh->PreEditChange(nullptr);
	Mesh->ReleaseResources();
	FlushRenderingCommands();

PRAGMA_DISABLE_DEPRECATION_WARNINGS
	// Move old morph target objects out of the way (reimport)
	for (UMorphTarget* Old : Mesh->MorphTargets)
	{
		if (Old)
		{
			Old->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors | REN_DoNotDirty | REN_NonTransactional | REN_ForceNoResetLoaders);
		}
	}
	Mesh->MorphTargets.Empty();
	Mesh->Materials.Empty();
	Mesh->RefSkeleton = Build.RefSkeleton;
	for (int32 i = 0; i < SlotIndices.Num(); ++i)
	{
		UMaterialInterface* Material = SlotMaterials.IsValidIndex(SlotIndices[i]) ? SlotMaterials[SlotIndices[i]] : nullptr;
		const FName SlotName = Build.Slots.IsValidIndex(SlotIndices[i]) ? Build.Slots[SlotIndices[i]].SlotName : NAME_None;
		Mesh->Materials.Add(FSkeletalMaterial(Material, true, false, SlotName, SlotName));
	}
PRAGMA_ENABLE_DEPRECATION_WARNINGS

	FSkeletalMeshModel* ImportedModel = Mesh->GetImportedModel();
	ImportedModel->LODModels.Empty();
	ImportedModel->LODModels.Add(new FSkeletalMeshLODModel());
	FSkeletalMeshLODModel& LODModel = ImportedModel->LODModels[0];
	LODModel.NumTexCoords = 1;

	Mesh->ResetLODInfo();
	FSkeletalMeshLODInfo& LODInfo = Mesh->AddLODInfo();
	LODInfo.ScreenSize = 1.f;
	LODInfo.LODHysteresis = 0.02f;
	LODInfo.BuildSettings.bRecomputeNormals = !Build.bHasNormals;
	LODInfo.BuildSettings.bRecomputeTangents = true;
	LODInfo.BuildSettings.bUseMikkTSpace = true;

	IMeshUtilities& MeshUtilities = FModuleManager::Get().LoadModuleChecked<IMeshUtilities>(TEXT("MeshUtilities"));
	IMeshUtilities::MeshBuildOptions BuildOptions;
	BuildOptions.bComputeNormals = !Build.bHasNormals;
	BuildOptions.bComputeTangents = true;
	BuildOptions.bUseMikkTSpace = true;
	BuildOptions.bRemoveDegenerateTriangles = false;

	TArray<FText> WarningMessages;
	TArray<FName> WarningNames;
	if (!MeshUtilities.BuildSkeletalMesh(LODModel, Mesh->GetName(), Build.RefSkeleton, Build.Influences, Build.Wedges, Faces,
		Build.Points, Build.PointToOriginalMap, BuildOptions, &WarningMessages, &WarningNames))
	{
		OutError = TEXT("Unreal's skeletal mesh builder failed.");
		for (const FText& W : WarningMessages)
		{
			OutError += TEXT("\n") + W.ToString();
		}
		return false;
	}
	for (const FText& W : WarningMessages)
	{
		UE_LOG(LogVRoidImporter, Warning, TEXT("%s: %s"), *Mesh->GetName(), *W.ToString());
	}

	USkeletalMesh::CalculateRequiredBones(LODModel, Build.RefSkeleton, nullptr);
	Mesh->SetImportedBounds(FBoxSphereBounds(Bounds));
	Mesh->CalculateInvRefMatrices();

	// Morph targets (glTF targets / VRM blend shapes)
	if (bImportMorphTargets && Build.Morphs.Num() > 0)
	{
		TArray<TArray<int32>> PointToRender;
		PointToRender.SetNum(Build.Points.Num());
		for (int32 v = 0; v < LODModel.MeshToImportVertexMap.Num(); ++v)
		{
			const int32 Point = LODModel.MeshToImportVertexMap[v];
			if (PointToRender.IsValidIndex(Point)) PointToRender[Point].Add(v);
		}
		for (const FVRoidMorphDef& Morph : Build.Morphs)
		{
			TArray<FMorphTargetDelta> Deltas;
			for (int32 k = 0; k < Morph.Points.Num(); ++k)
			{
				if (!PointToRender.IsValidIndex(Morph.Points[k])) continue;
				for (int32 RenderVertex : PointToRender[Morph.Points[k]])
				{
					FMorphTargetDelta Delta;
					Delta.PositionDelta = Morph.DeltaPositions[k];
					Delta.TangentZDelta = Morph.DeltaNormals[k];
					Delta.SourceIdx = (uint32)RenderVertex;
					Deltas.Add(Delta);
				}
			}
			if (Deltas.Num() == 0) continue;
			UMorphTarget* MorphTarget = NewObject<UMorphTarget>(Mesh, FName(*Morph.Name));
			MorphTarget->PopulateDeltas(Deltas, 0, LODModel.Sections);
			Mesh->RegisterMorphTarget(MorphTarget, false);
		}
		Mesh->InitMorphTargets();
	}

	// Attach to the model's own skeleton (initialised from the first mesh; split parts add nothing new)
	if (!Skeleton->MergeAllBonesToBoneTree(Mesh))
	{
		OutError = FString::Printf(TEXT("The bone hierarchy of '%s' is not compatible with skeleton '%s'."), *Mesh->GetName(), *Skeleton->GetName());
		return false;
	}
PRAGMA_DISABLE_DEPRECATION_WARNINGS
	Mesh->Skeleton = Skeleton;
PRAGMA_ENABLE_DEPRECATION_WARNINGS

	Mesh->PostEditChange();
	Mesh->MarkPackageDirty();
	return true;
}

UPhysicsAsset* VRoidAssetUtils::CreatePhysicsAsset(const FString& PackagePath, const FString& AssetName, const FVRoidImportBuild& Build, USkeletalMesh* PreviewMesh)
{
	struct FPendingShape
	{
		FVector Offset;
		FVector Tail;
		float Radius;
		bool bCapsule;
	};
	TMap<FName, TArray<FPendingShape>> ShapesPerBone;
	for (const FVRMColliderRaw& C : Build.Model.Colliders)
	{
		const int32 Bone = Build.NodeToBone.IsValidIndex(C.Node) ? Build.NodeToBone[C.Node] : INDEX_NONE;
		if (Bone == INDEX_NONE || C.Radius <= 0.f) continue;
		FPendingShape Shape;
		Shape.Offset = Build.ConvertPosition(C.Offset);
		Shape.Tail = Build.ConvertPosition(C.Tail);
		Shape.Radius = C.Radius * 100.f;
		Shape.bCapsule = C.bCapsule && !Shape.Offset.Equals(Shape.Tail, 0.01f);
		ShapesPerBone.FindOrAdd(Build.Bones[Bone].Name).Add(Shape);
	}
	if (ShapesPerBone.Num() == 0)
	{
		return nullptr;
	}

	bool bCreated = false;
	UPhysicsAsset* PhysicsAsset = VRoidAssetUtils::FindOrCreateAsset<UPhysicsAsset>(PackagePath, AssetName, bCreated);
	if (!PhysicsAsset)
	{
		return nullptr;
	}
	PhysicsAsset->PreEditChange(nullptr);
	PhysicsAsset->SkeletalBodySetups.Empty();
	PhysicsAsset->ConstraintSetup.Empty();

	for (const auto& Pair : ShapesPerBone)
	{
		USkeletalBodySetup* Body = NewObject<USkeletalBodySetup>(PhysicsAsset, NAME_None, RF_Transactional);
		Body->BoneName = Pair.Key;
		Body->PhysicsType = PhysType_Kinematic; // follows the animation, provides collision for gameplay
		for (const FPendingShape& Shape : Pair.Value)
		{
			if (Shape.bCapsule)
			{
				const FVector Axis = Shape.Tail - Shape.Offset;
				FKSphylElem Capsule;
				Capsule.Center = (Shape.Offset + Shape.Tail) * 0.5f;
				Capsule.Rotation = FRotationMatrix::MakeFromZ(Axis.GetSafeNormal()).Rotator();
				Capsule.Radius = Shape.Radius;
				Capsule.Length = Axis.Size();
				Body->AggGeom.SphylElems.Add(Capsule);
			}
			else
			{
				FKSphereElem Sphere(Shape.Radius);
				Sphere.Center = Shape.Offset;
				Body->AggGeom.SphereElems.Add(Sphere);
			}
		}
		PhysicsAsset->SkeletalBodySetups.Add(Body);
	}

	PhysicsAsset->UpdateBodySetupIndexMap();
	PhysicsAsset->UpdateBoundsBodiesArray();
	if (PreviewMesh)
	{
		PhysicsAsset->SetPreviewMesh(PreviewMesh);
	}
	PhysicsAsset->PostEditChange();
	PhysicsAsset->MarkPackageDirty();
	if (bCreated)
	{
		FAssetRegistryModule::AssetCreated(PhysicsAsset);
	}
	return PhysicsAsset;
}

namespace
{
	/** Every bone of the model that already exists in the skeleton must have the same parent there. */
	bool IsSkeletonCompatible(const USkeleton* Skeleton, const FReferenceSkeleton& ModelRef)
	{
		const FReferenceSkeleton& SkelRef = Skeleton->GetReferenceSkeleton();
		if (SkelRef.GetRawBoneNum() == 0)
		{
			return true;
		}
		if (ModelRef.GetRawBoneNum() == 0 || SkelRef.GetBoneName(0) != ModelRef.GetBoneName(0))
		{
			return false;
		}
		for (int32 i = 1; i < ModelRef.GetRawBoneNum(); ++i)
		{
			const int32 SkelIndex = SkelRef.FindBoneIndex(ModelRef.GetBoneName(i));
			if (SkelIndex == INDEX_NONE)
			{
				continue;
			}
			const int32 SkelParent = SkelRef.GetParentIndex(SkelIndex);
			const int32 ModelParent = ModelRef.GetParentIndex(i);
			if (SkelParent == INDEX_NONE || ModelParent == INDEX_NONE || SkelRef.GetBoneName(SkelParent) != ModelRef.GetBoneName(ModelParent))
			{
				return false;
			}
		}
		return true;
	}
}

USkeleton* VRoidAssetUtils::FindOrCreateModelSkeleton(const FString& PackagePath, const FString& BaseName, const FVRoidImportBuild& Build)
{
	for (int32 Attempt = 0; Attempt < 100; ++Attempt)
	{
		const FString Name = Attempt == 0 ? BaseName : FString::Printf(TEXT("%s_%d"), *BaseName, Attempt + 1);
		const FString ObjectPath = PackagePath / Name + TEXT(".") + Name;

		// Never touch an unrelated asset of another class with that name.
		if (UObject* Existing = LoadObject<UObject>(nullptr, *ObjectPath, nullptr, LOAD_NoWarn | LOAD_Quiet))
		{
			USkeleton* ExistingSkeleton = Cast<USkeleton>(Existing);
			if (ExistingSkeleton && IsSkeletonCompatible(ExistingSkeleton, Build.RefSkeleton))
			{
				return ExistingSkeleton; // reimport: keep the skeleton and everything made for it
			}
			continue;
		}

		bool bCreated = false;
		USkeleton* Skeleton = FindOrCreateAsset<USkeleton>(PackagePath, Name, bCreated);
		if (!Skeleton)
		{
			return nullptr;
		}
		Skeleton->MarkPackageDirty();
		if (bCreated)
		{
			FAssetRegistryModule::AssetCreated(Skeleton);
		}
		return Skeleton;
	}
	return nullptr;
}

UAnimBlueprint* VRoidAssetUtils::GetOrCreatePostProcessAnimBlueprint(const FString& PackagePath, const FString& Name, USkeleton* Skeleton, bool bRetargetFromBase)
{
	const FString PackageName = PackagePath / Name;
	if (UAnimBlueprint* Existing = LoadObject<UAnimBlueprint>(nullptr, *(PackageName + TEXT(".") + Name), nullptr, LOAD_NoWarn | LOAD_Quiet))
	{
		if (Existing->TargetSkeleton == Skeleton)
		{
			return Existing; // keep user edits on reimport
		}
		UE_LOG(LogVRoidImporter, Warning, TEXT("%s exists but targets another skeleton; it is left untouched."), *Name);
		return nullptr;
	}
	if (!Skeleton)
	{
		return nullptr;
	}

	UPackage* Package = CreatePackage(*PackageName);
	UAnimBlueprint* AnimBlueprint = Cast<UAnimBlueprint>(FKismetEditorUtilities::CreateBlueprint(
		UAnimInstance::StaticClass(), Package, FName(*Name), BPTYPE_Normal,
		UAnimBlueprint::StaticClass(), UAnimBlueprintGeneratedClass::StaticClass(), NAME_None));
	if (!AnimBlueprint)
	{
		return nullptr;
	}
	AnimBlueprint->TargetSkeleton = Skeleton;
	if (UAnimBlueprintGeneratedClass* Generated = Cast<UAnimBlueprintGeneratedClass>(AnimBlueprint->GeneratedClass))
	{
		Generated->TargetSkeleton = Skeleton;
	}

	UEdGraph* AnimGraph = nullptr;
	for (UEdGraph* Graph : AnimBlueprint->FunctionGraphs)
	{
		if (Graph && Graph->GetFName() == UEdGraphSchema_K2::GN_AnimGraph)
		{
			AnimGraph = Graph;
			break;
		}
	}

	if (AnimGraph)
	{
		TArray<UAnimGraphNode_Root*> Roots;
		AnimGraph->GetNodesOfClass(Roots);

		// Input Pose -> [VRoid Retarget From Base] -> VRoid Spring Bones -> Output Pose
		TArray<UEdGraphNode*> Chain;
		{
			FGraphNodeCreator<UAnimGraphNode_LinkedInputPose> Creator(*AnimGraph);
			UAnimGraphNode_LinkedInputPose* Node = Creator.CreateNode(false);
			Creator.Finalize();
			Chain.Add(Node);
		}
		if (bRetargetFromBase)
		{
			FGraphNodeCreator<UAnimGraphNode_VRoidRetargetFromBase> Creator(*AnimGraph);
			UAnimGraphNode_VRoidRetargetFromBase* Node = Creator.CreateNode(false);
			Creator.Finalize();
			Chain.Add(Node);
		}
		{
			FGraphNodeCreator<UAnimGraphNode_VRoidSpringBones> Creator(*AnimGraph);
			UAnimGraphNode_VRoidSpringBones* Node = Creator.CreateNode(false);
			Creator.Finalize();
			Chain.Add(Node);
		}
		if (Roots.Num() > 0)
		{
			Chain.Add(Roots[0]);
		}

		const int32 Step = 350;
		const int32 RootX = Roots.Num() > 0 ? Roots[0]->NodePosX : 0;
		const int32 RootY = Roots.Num() > 0 ? Roots[0]->NodePosY : 0;
		const int32 NumCreated = Chain.Num() - (Roots.Num() > 0 ? 1 : 0);
		for (int32 i = 0; i < NumCreated; ++i)
		{
			Chain[i]->NodePosX = RootX - Step * (NumCreated - i);
			Chain[i]->NodePosY = RootY;
		}

		const UEdGraphSchema* Schema = AnimGraph->GetSchema();
		bool bWired = Schema && Roots.Num() > 0;
		for (int32 i = 0; i + 1 < Chain.Num() && Schema; ++i)
		{
			UEdGraphPin* Out = FindPosePin(Chain[i], EGPD_Output);
			UEdGraphPin* In = FindPosePin(Chain[i + 1], EGPD_Input);
			bWired &= Out && In && Schema->TryCreateConnection(Out, In);
		}
		if (!bWired)
		{
			UE_LOG(LogVRoidImporter, Warning, TEXT("Could not wire every pin of %s; open it and connect Input Pose -> VRoid nodes -> Output Pose."), *Name);
		}
	}

	FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(AnimBlueprint);
	FKismetEditorUtilities::CompileBlueprint(AnimBlueprint);
	AnimBlueprint->MarkPackageDirty();
	FAssetRegistryModule::AssetCreated(AnimBlueprint);
	return AnimBlueprint;
}

UBlueprint* VRoidAssetUtils::GetOrCreateCharacterBlueprint(const FString& PackagePath, const FString& Name, USkeletalMesh* BaseMesh,
	UClass* BaseAnimClass, USkeletalMesh* ModelMesh, const TArray<FCharacterPart>& Parts, const FBox& ModelBounds)
{
	const FString PackageName = PackagePath / Name;
	UBlueprint* Blueprint = LoadObject<UBlueprint>(nullptr, *(PackageName + TEXT(".") + Name), nullptr, LOAD_NoWarn | LOAD_Quiet);
	bool bCreated = false;
	if (Blueprint)
	{
		if (!Blueprint->ParentClass || !Blueprint->ParentClass->IsChildOf(AVRoidCharacter::StaticClass()))
		{
			UE_LOG(LogVRoidImporter, Warning, TEXT("%s exists but is not a VRoid Character Blueprint; it is left untouched."), *Name);
			return nullptr;
		}
	}
	else
	{
		if (FindObject<UObject>(nullptr, *(PackageName + TEXT(".") + Name)) || FPackageName::DoesPackageExist(PackageName))
		{
			UE_LOG(LogVRoidImporter, Warning, TEXT("%s already exists as another asset type; no character Blueprint was created."), *Name);
			return nullptr;
		}
		UPackage* Package = CreatePackage(*PackageName);
		Blueprint = FKismetEditorUtilities::CreateBlueprint(AVRoidCharacter::StaticClass(), Package, FName(*Name), BPTYPE_Normal,
			UBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass(), NAME_None);
		if (!Blueprint)
		{
			return nullptr;
		}
		bCreated = true;
	}

	// Split parts: one Skeletal Mesh Component per group, attached to the native VRoidModel component.
	USimpleConstructionScript* SCS = Blueprint->SimpleConstructionScript;
	const AVRoidCharacter* NativeDefaults = GetDefault<AVRoidCharacter>();
	if (SCS && NativeDefaults->VRoidModel)
	{
		for (const FCharacterPart& Part : Parts)
		{
			if (!Part.Mesh)
			{
				continue;
			}
			const FName VariableName(*FString::Printf(TEXT("VRoid_%s"), *ObjectTools::SanitizeObjectName(Part.Group)));
			USCS_Node* Node = SCS->FindSCSNode(VariableName);
			if (!Node)
			{
				Node = SCS->CreateNode(USkeletalMeshComponent::StaticClass(), VariableName);
				Node->SetParent(NativeDefaults->VRoidModel);
				SCS->AddNode(Node);
			}
			if (USkeletalMeshComponent* Template = Cast<USkeletalMeshComponent>(Node->ComponentTemplate))
			{
				Template->Modify();
				Template->SkeletalMesh = Part.Mesh;
				Template->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			}
		}
	}

	FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Blueprint);
	FKismetEditorUtilities::CompileBlueprint(Blueprint);

	// Defaults of the inherited native components live on the generated class' default object.
	AVRoidCharacter* Defaults = Blueprint->GeneratedClass ? Cast<AVRoidCharacter>(Blueprint->GeneratedClass->GetDefaultObject()) : nullptr;
	if (!Defaults)
	{
		UE_LOG(LogVRoidImporter, Warning, TEXT("%s could not be compiled; set its meshes manually."), *Name);
		return Blueprint;
	}
	Defaults->Modify();

	const float Height = ModelBounds.IsValid ? FMath::Max(ModelBounds.Max.Z, 60.f) : 160.f;
	const float HalfHeight = Height * 0.5f;
	const float Radius = FMath::Clamp(HalfHeight * 0.32f, 15.f, 60.f);
	if (UCapsuleComponent* Capsule = Defaults->GetCapsuleComponent())
	{
		Capsule->Modify();
		Capsule->InitCapsuleSize(Radius, HalfHeight);
	}
	if (USkeletalMeshComponent* Base = Defaults->GetMesh())
	{
		Base->Modify();
		Base->SkeletalMesh = BaseMesh;
		if (BaseAnimClass)
		{
			Base->AnimClass = BaseAnimClass;
		}
		Base->SetRelativeLocation_Direct(FVector(0.f, 0.f, -HalfHeight));
		Base->SetRelativeRotation_Direct(FRotator(0.f, -90.f, 0.f));
	}
	if (Defaults->VRoidModel)
	{
		Defaults->VRoidModel->Modify();
		Defaults->VRoidModel->SkeletalMesh = ModelMesh;
	}

	Blueprint->MarkPackageDirty();
	if (bCreated)
	{
		FAssetRegistryModule::AssetCreated(Blueprint);
	}
	return Blueprint;
}

void VRoidAssetUtils::SaveAssets(const TArray<UObject*>& Assets)
{
	TArray<UPackage*> Packages;
	for (UObject* Asset : Assets)
	{
		if (Asset)
		{
			Packages.AddUnique(Asset->GetOutermost());
		}
	}
	if (Packages.Num() > 0)
	{
		UEditorLoadingAndSavingUtils::SavePackages(Packages, false);
	}
}
