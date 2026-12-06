// VRoid Importer - conversion of a parsed VRM model into Unreal-space skeleton / mesh build data.
#pragma once

#include "CoreMinimal.h"
#include "VRMModel.h"
#include "ReferenceSkeleton.h"
#include "Rendering/SkeletalMeshLODImporterData.h"

class USkeleton;
class UVRoidModelData;

struct FVRoidBoneDef
{
	FName Name;
	int32 Parent = INDEX_NONE;
	FTransform World = FTransform::Identity;
	FTransform Local = FTransform::Identity;
	/** Source glTF node, INDEX_NONE for synthetic bones. */
	int32 Node = INDEX_NONE;
	/** VRM humanoid name if this bone is a humanoid bone. */
	FString Humanoid;
};

struct FVRoidMorphDef
{
	FString Name;
	TArray<int32> Points;
	TArray<FVector> DeltaPositions;
	TArray<FVector> DeltaNormals;
};

struct FVRoidSlotDef
{
	FName SlotName;
	/** glTF material index (INDEX_NONE for the default material). */
	int32 Material = INDEX_NONE;
};

struct FVRoidBuildOptions
{
	bool bRenameHumanoidBones = true;
	bool bImportMorphTargets = true;
};

class FVRoidImportBuild
{
public:
	FVRMModel Model;
	FString ModelName;

	/** True when the model faces -Z in glTF space (VRM 0.x convention). */
	bool bFacesNegativeZ = true;

	TArray<FVRoidBoneDef> Bones;
	TArray<int32> NodeToBone;
	FReferenceSkeleton RefSkeleton;
	FName RootBoneName;
	FName HipsBoneName;

	TArray<FVector> Points;
	TArray<int32> PointToOriginalMap;
	TArray<SkeletalMeshImportData::FVertInfluence> Influences;
	TArray<SkeletalMeshImportData::FMeshWedge> Wedges;
	TArray<SkeletalMeshImportData::FMeshFace> Faces;
	bool bHasNormals = true;
	FBox Bounds = FBox(ForceInit);

	TArray<FVRoidSlotDef> Slots;
	TArray<FVRoidMorphDef> Morphs;

	TArray<FString> Warnings;

	/**
	 * Converts the model. When BaseSkeleton is set the bone hierarchy is made compatible with it
	 * (missing intermediate bones are inserted, conflicting non humanoid bones renamed).
	 */
	bool Build(const USkeleton* BaseSkeleton, const FVRoidBuildOptions& Options, FString& OutError);

	/** Creates the runtime data. If RelevantBones is set, only spring chains moving those bones are kept. */
	UVRoidModelData* CreateModelData(UObject* Outer, const TSet<int32>* RelevantBones) const;

	/** Bones (and their ancestors) influencing the faces of the given slots. */
	TSet<int32> GatherRelevantBones(const TArray<int32>& SlotIndices) const;

	// Coordinate conversion glTF -> Unreal (character faces +Y, Z up, centimetres)
	FVector ConvertDirection(const FVector& V) const;
	FVector ConvertPosition(const FVector& V) const { return ConvertDirection(V) * 100.f; }
	FQuat ConvertRotation(const FQuat& Q) const;
	FVector ConvertScale(const FVector& S) const { return FVector(S.X, S.Z, S.Y); }
	FTransform ConvertTransform(const FTransform& T) const;

	/** Unreal world transform of a glTF node. */
	FTransform NodeWorldUE(int32 Node) const;

	static FString GetVRoidBoneName(const FString& HumanoidName, int32 SpecVersion);

private:
	bool BuildSkeleton(const USkeleton* BaseSkeleton, const FVRoidBuildOptions& Options, FString& OutError);
	bool BuildGeometry(const FVRoidBuildOptions& Options, FString& OutError);
};
