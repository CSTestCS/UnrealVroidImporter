#include "VRoidImportBuild.h"
#include "VRoidImporterLog.h"
#include "VRoidModelData.h"
#include "Animation/Skeleton.h"
#include "ObjectTools.h"

namespace
{
	FString SanitizeBoneName(const FString& In)
	{
		FString Out = In.TrimStartAndEnd();
		for (TCHAR& C : Out)
		{
			if (FChar::IsWhitespace(C) || C == TEXT('"') || C == TEXT('\'') || C == TEXT(','))
			{
				C = TEXT('_');
			}
		}
		return Out.IsEmpty() ? FString(TEXT("Bone")) : Out;
	}

	TArray<int32> DepthFirstOrder(const TArray<FVRoidBoneDef>& Bones)
	{
		TArray<TArray<int32>> Children;
		Children.SetNum(Bones.Num());
		TArray<int32> Roots;
		for (int32 i = 0; i < Bones.Num(); ++i)
		{
			if (Bones[i].Parent == INDEX_NONE)
			{
				Roots.Add(i);
			}
			else
			{
				Children[Bones[i].Parent].Add(i);
			}
		}
		TArray<int32> Order;
		TFunction<void(int32)> Visit = [&](int32 Index)
		{
			Order.Add(Index);
			for (int32 Child : Children[Index])
			{
				Visit(Child);
			}
		};
		for (int32 R : Roots)
		{
			Visit(R);
		}
		return Order;
	}

	bool IsAncestor(const TArray<FVRoidBoneDef>& Bones, int32 Ancestor, int32 Bone)
	{
		for (int32 P = Bones[Bone].Parent; P != INDEX_NONE; P = Bones[P].Parent)
		{
			if (P == Ancestor) return true;
		}
		return false;
	}
}

FString FVRoidImportBuild::GetVRoidBoneName(const FString& H, int32 SpecVersion)
{
	static const TMap<FString, FString> Common = []()
	{
		TMap<FString, FString> M;
		M.Add(TEXT("hips"), TEXT("J_Bip_C_Hips"));
		M.Add(TEXT("spine"), TEXT("J_Bip_C_Spine"));
		M.Add(TEXT("chest"), TEXT("J_Bip_C_Chest"));
		M.Add(TEXT("upperChest"), TEXT("J_Bip_C_UpperChest"));
		M.Add(TEXT("neck"), TEXT("J_Bip_C_Neck"));
		M.Add(TEXT("head"), TEXT("J_Bip_C_Head"));
		M.Add(TEXT("jaw"), TEXT("J_Bip_C_Jaw"));
		M.Add(TEXT("leftEye"), TEXT("J_Adj_L_FaceEye"));
		M.Add(TEXT("rightEye"), TEXT("J_Adj_R_FaceEye"));
		const TCHAR* Sides[2][2] = { { TEXT("left"), TEXT("L") }, { TEXT("right"), TEXT("R") } };
		for (int32 s = 0; s < 2; ++s)
		{
			const FString Side = Sides[s][0];
			const FString S = Sides[s][1];
			M.Add(Side + TEXT("Shoulder"), FString::Printf(TEXT("J_Bip_%s_Shoulder"), *S));
			M.Add(Side + TEXT("UpperArm"), FString::Printf(TEXT("J_Bip_%s_UpperArm"), *S));
			M.Add(Side + TEXT("LowerArm"), FString::Printf(TEXT("J_Bip_%s_LowerArm"), *S));
			M.Add(Side + TEXT("Hand"), FString::Printf(TEXT("J_Bip_%s_Hand"), *S));
			M.Add(Side + TEXT("UpperLeg"), FString::Printf(TEXT("J_Bip_%s_UpperLeg"), *S));
			M.Add(Side + TEXT("LowerLeg"), FString::Printf(TEXT("J_Bip_%s_LowerLeg"), *S));
			M.Add(Side + TEXT("Foot"), FString::Printf(TEXT("J_Bip_%s_Foot"), *S));
			M.Add(Side + TEXT("Toes"), FString::Printf(TEXT("J_Bip_%s_ToeBase"), *S));
			const TCHAR* Fingers[4][2] = { { TEXT("Index"), TEXT("Index") }, { TEXT("Middle"), TEXT("Middle") }, { TEXT("Ring"), TEXT("Ring") }, { TEXT("Little"), TEXT("Little") } };
			for (int32 f = 0; f < 4; ++f)
			{
				M.Add(Side + Fingers[f][0] + TEXT("Proximal"), FString::Printf(TEXT("J_Bip_%s_%s1"), *S, Fingers[f][1]));
				M.Add(Side + Fingers[f][0] + TEXT("Intermediate"), FString::Printf(TEXT("J_Bip_%s_%s2"), *S, Fingers[f][1]));
				M.Add(Side + Fingers[f][0] + TEXT("Distal"), FString::Printf(TEXT("J_Bip_%s_%s3"), *S, Fingers[f][1]));
			}
			M.Add(Side + TEXT("ThumbDistal"), FString::Printf(TEXT("J_Bip_%s_Thumb3"), *S));
		}
		return M;
	}();

	// Thumbs differ between VRM 0.x (Proximal/Intermediate/Distal) and 1.0 (Metacarpal/Proximal/Distal).
	for (const TCHAR* Side : { TEXT("left"), TEXT("right") })
	{
		const FString S = FString(Side) == TEXT("left") ? TEXT("L") : TEXT("R");
		if (H == FString(Side) + TEXT("ThumbMetacarpal")) return FString::Printf(TEXT("J_Bip_%s_Thumb1"), *S);
		if (H == FString(Side) + TEXT("ThumbIntermediate")) return FString::Printf(TEXT("J_Bip_%s_Thumb2"), *S);
		if (H == FString(Side) + TEXT("ThumbProximal")) return FString::Printf(TEXT("J_Bip_%s_Thumb%d"), *S, SpecVersion >= 1 ? 2 : 1);
	}

	const FString* Found = Common.Find(H);
	return Found ? *Found : FString();
}

FVector FVRoidImportBuild::ConvertDirection(const FVector& V) const
{
	// glTF: right handed, Y up. Unreal: left handed, Z up. The character is made to face +Y
	// (same convention as the UE4 mannequin), so a Character blueprint uses the usual -90 yaw.
	return bFacesNegativeZ ? FVector(-V.X, -V.Z, V.Y) : FVector(V.X, V.Z, V.Y);
}

FQuat FVRoidImportBuild::ConvertRotation(const FQuat& Q) const
{
	// The axis conversion C is a reflection (det = -1): q' = (-(C * q.xyz), q.w)
	const FVector Axis = ConvertDirection(FVector(Q.X, Q.Y, Q.Z));
	return FQuat(-Axis.X, -Axis.Y, -Axis.Z, Q.W).GetNormalized();
}

FTransform FVRoidImportBuild::ConvertTransform(const FTransform& T) const
{
	return FTransform(ConvertRotation(T.GetRotation()), ConvertPosition(T.GetTranslation()), ConvertScale(T.GetScale3D()));
}

FTransform FVRoidImportBuild::NodeWorldUE(int32 Node) const
{
	return Model.Nodes.IsValidIndex(Node) ? ConvertTransform(Model.Nodes[Node].World) : FTransform::Identity;
}

bool FVRoidImportBuild::Build(const USkeleton* BaseSkeleton, const FVRoidBuildOptions& Options, FString& OutError)
{
	Warnings.Reset();
	if (!BuildSkeleton(BaseSkeleton, Options, OutError))
	{
		return false;
	}
	return BuildGeometry(Options, OutError);
}

bool FVRoidImportBuild::BuildSkeleton(const USkeleton* BaseSkeleton, const FVRoidBuildOptions& Options, FString& OutError)
{
	const TArray<FVRMNode>& Nodes = Model.Nodes;
	const int32 NumNodes = Nodes.Num();

	// --- Facing direction: VRM 0.x faces -Z, VRM 1.0 faces +Z. Detect from the arms when possible.
	{
		const int32* L = Model.Humanoid.Find(TEXT("leftUpperArm"));
		const int32* R = Model.Humanoid.Find(TEXT("rightUpperArm"));
		if (L && R && Nodes.IsValidIndex(*L) && Nodes.IsValidIndex(*R) &&
			!FMath::IsNearlyEqual(Nodes[*L].World.GetLocation().X, Nodes[*R].World.GetLocation().X))
		{
			bFacesNegativeZ = Nodes[*L].World.GetLocation().X < Nodes[*R].World.GetLocation().X;
		}
		else
		{
			bFacesNegativeZ = Model.SpecVersion == 0;
		}
	}

	// --- Which nodes become bones
	TArray<bool> Needed;
	Needed.Init(false, NumNodes);
	auto Mark = [&](int32 N) { if (Nodes.IsValidIndex(N)) Needed[N] = true; };
	for (const FVRMSkin& Skin : Model.Skins)
	{
		for (int32 J : Skin.Joints) Mark(J);
	}
	for (int32 i = 0; i < NumNodes; ++i)
	{
		if (Nodes[i].Mesh != INDEX_NONE && Nodes[i].Skin == INDEX_NONE) Mark(i);
	}
	for (const auto& Pair : Model.Humanoid) Mark(Pair.Value);
	for (const FVRMSpringRaw& S : Model.Springs)
	{
		Mark(S.Center);
		for (const FVRMJointRaw& J : S.Joints)
		{
			Mark(J.Node);
			Mark(J.TailNode);
		}
	}
	for (const FVRMColliderRaw& C : Model.Colliders) Mark(C.Node);
	for (int32 i = 0; i < NumNodes; ++i)
	{
		if (Needed[i])
		{
			for (int32 P = Nodes[i].Parent; P != INDEX_NONE; P = Nodes[P].Parent) Needed[P] = true;
		}
	}

	// --- Names (humanoid bones get the standard VRoid names so every model shares the base bones)
	TMap<int32, FString> NodeHumanoid;
	for (const auto& Pair : Model.Humanoid) NodeHumanoid.Add(Pair.Value, Pair.Key);

	TArray<FString> NodeNames;
	NodeNames.SetNum(NumNodes);
	for (int32 i = 0; i < NumNodes; ++i) NodeNames[i] = SanitizeBoneName(Nodes[i].Name);
	if (Options.bRenameHumanoidBones)
	{
		for (const auto& Pair : Model.Humanoid)
		{
			const FString Std = GetVRoidBoneName(Pair.Key, Model.SpecVersion);
			if (!Std.IsEmpty()) NodeNames[Pair.Value] = Std;
		}
	}

	// --- Hierarchy
	const int32* HipsPtr = Model.Humanoid.Find(TEXT("hips"));
	const int32 HipsNode = HipsPtr ? *HipsPtr : INDEX_NONE;

	TArray<int32> Tops;
	for (int32 i = 0; i < NumNodes; ++i)
	{
		if (Needed[i] && Nodes[i].Parent == INDEX_NONE) Tops.Add(i);
	}
	if (Tops.Num() == 0)
	{
		OutError = TEXT("The model has no skeleton or mesh nodes.");
		return false;
	}

	TArray<FVRoidBoneDef> Temp;
	TArray<int32> NodeToTemp;
	NodeToTemp.Init(INDEX_NONE, NumNodes);

	// A single top node that is not the hips becomes "Root"; otherwise a synthetic "Root" is added.
	const bool bSyntheticRoot = !(Tops.Num() == 1 && Tops[0] != HipsNode && Nodes[Tops[0]].Mesh == INDEX_NONE);
	if (bSyntheticRoot)
	{
		FVRoidBoneDef RootDef;
		RootDef.Name = TEXT("Root");
		Temp.Add(RootDef);
	}

	TFunction<void(int32, int32)> AddNode = [&](int32 Node, int32 ParentTemp)
	{
		if (!Needed[Node]) return;
		FVRoidBoneDef Def;
		Def.Name = FName(*NodeNames[Node]);
		Def.Parent = ParentTemp;
		Def.World = NodeWorldUE(Node);
		Def.Node = Node;
		if (const FString* H = NodeHumanoid.Find(Node)) Def.Humanoid = *H;
		const int32 Index = Temp.Add(Def);
		NodeToTemp[Node] = Index;
		for (int32 Child : Nodes[Node].Children)
		{
			if (Nodes.IsValidIndex(Child)) AddNode(Child, Index);
		}
	};
	for (int32 Top : Tops)
	{
		AddNode(Top, bSyntheticRoot ? 0 : INDEX_NONE);
	}
	if (!bSyntheticRoot)
	{
		Temp[0].Name = TEXT("Root");
		if (!Temp[0].World.GetRotation().IsIdentity(1e-3f) || !Temp[0].World.GetScale3D().Equals(FVector::OneVector, 1e-3f))
		{
			Warnings.Add(FString::Printf(TEXT("Top node '%s' has a rotation/scale; it was renamed 'Root'. Animations that key the root may need care."), *Nodes[Tops[0]].Name));
		}
	}

	// Unique names (FName comparison is case insensitive, like bone lookups)
	{
		TSet<FName> Used;
		for (int32 Index : DepthFirstOrder(Temp))
		{
			const FString BaseName = Temp[Index].Name.ToString();
			FName Name = Temp[Index].Name;
			int32 Suffix = 1;
			while (Used.Contains(Name))
			{
				Name = FName(*FString::Printf(TEXT("%s_%d"), *BaseName, Suffix++));
			}
			Temp[Index].Name = Name;
			Used.Add(Name);
		}
	}

	// --- Make the hierarchy compatible with the established base skeleton
	if (BaseSkeleton)
	{
		const FReferenceSkeleton& BaseRef = BaseSkeleton->GetReferenceSkeleton();
		auto FindTemp = [&Temp](const FName& Name) { return Temp.IndexOfByPredicate([&Name](const FVRoidBoneDef& B) { return B.Name == Name; }); };
		auto MakeUnique = [&](const FString& Wanted)
		{
			FName Name(*Wanted);
			int32 Suffix = 1;
			while (FindTemp(Name) != INDEX_NONE || BaseRef.FindBoneIndex(Name) != INDEX_NONE)
			{
				Name = FName(*FString::Printf(TEXT("%s_%d"), *Wanted, Suffix++));
			}
			return Name;
		};

		const int32 MaxIterations = Temp.Num() * 4 + 64;
		for (int32 Iteration = 0; Iteration < MaxIterations; ++Iteration)
		{
			bool bChanged = false;
			for (int32 Index : DepthFirstOrder(Temp))
			{
				if (Temp[Index].Parent == INDEX_NONE)
				{
					continue;
				}
				const int32 BaseIndex = BaseRef.FindBoneIndex(Temp[Index].Name);
				if (BaseIndex == INDEX_NONE)
				{
					continue; // new bone, will be merged into the base skeleton
				}
				const int32 BaseParent = BaseRef.GetParentIndex(BaseIndex);
				const FName ModelParent = Temp[Temp[Index].Parent].Name;
				if (BaseParent != INDEX_NONE && BaseRef.GetBoneName(BaseParent) == ModelParent)
				{
					continue; // compatible
				}

				const FString BoneLabel = Temp[Index].Name.ToString();

				// 1) Base has intermediate bones that this model lacks (e.g. no UpperChest): insert them.
				TArray<FName> Missing;
				bool bReachedModelParent = false;
				for (int32 A = BaseParent; A != INDEX_NONE; A = BaseRef.GetParentIndex(A))
				{
					const FName AName = BaseRef.GetBoneName(A);
					if (AName == ModelParent) { bReachedModelParent = true; break; }
					if (FindTemp(AName) != INDEX_NONE) break;
					Missing.Add(AName);
				}
				if (bReachedModelParent && Missing.Num() > 0)
				{
					int32 Parent = Temp[Index].Parent;
					for (int32 k = Missing.Num() - 1; k >= 0; --k)
					{
						FVRoidBoneDef Inserted;
						Inserted.Name = Missing[k];
						Inserted.Parent = Parent;
						Inserted.World = Temp[Parent].World;
						Parent = Temp.Add(Inserted);
					}
					Temp[Index].Parent = Parent;
					Warnings.Add(FString::Printf(TEXT("Inserted %d placeholder bone(s) above '%s' to match the base skeleton."), Missing.Num(), *BoneLabel));
					bChanged = true;
					break;
				}

				// 2) The model has extra intermediate bones (e.g. "Armature"): parent directly to the base parent.
				const int32 BaseParentInModel = BaseParent != INDEX_NONE ? FindTemp(BaseRef.GetBoneName(BaseParent)) : INDEX_NONE;
				if (BaseParentInModel != INDEX_NONE && IsAncestor(Temp, BaseParentInModel, Index))
				{
					Temp[Index].Parent = BaseParentInModel;
					Warnings.Add(FString::Printf(TEXT("Re-parented '%s' to '%s' to match the base skeleton."), *BoneLabel, *Temp[BaseParentInModel].Name.ToString()));
					bChanged = true;
					break;
				}

				// 3) Incompatible: rename so it becomes a new, model specific bone.
				const FName NewName = MakeUnique(BoneLabel + TEXT("_") + ModelName);
				if (!Temp[Index].Humanoid.IsEmpty())
				{
					Warnings.Add(FString::Printf(TEXT("Humanoid bone '%s' has a different parent than in the base skeleton and was renamed '%s'; base animations will not drive it."), *BoneLabel, *NewName.ToString()));
				}
				Temp[Index].Name = NewName;
				bChanged = true;
				break;
			}
			if (!bChanged)
			{
				break;
			}
		}
	}

	// --- Final, parent-first ordering
	const TArray<int32> Order = DepthFirstOrder(Temp);
	if (Order.Num() != Temp.Num() || Temp[Order[0]].Parent != INDEX_NONE)
	{
		OutError = TEXT("Failed to build a single rooted bone hierarchy.");
		return false;
	}
	TArray<int32> TempToFinal;
	TempToFinal.Init(INDEX_NONE, Temp.Num());
	for (int32 i = 0; i < Order.Num(); ++i) TempToFinal[Order[i]] = i;

	Bones.Reset();
	for (int32 i = 0; i < Order.Num(); ++i)
	{
		FVRoidBoneDef Def = Temp[Order[i]];
		Def.Parent = Def.Parent != INDEX_NONE ? TempToFinal[Def.Parent] : INDEX_NONE;
		Def.Local = Def.Parent != INDEX_NONE ? Def.World.GetRelativeTransform(Bones[Def.Parent].World) : Def.World;
		Def.Local.NormalizeRotation();
		Bones.Add(Def);
	}

	NodeToBone.Init(INDEX_NONE, NumNodes);
	for (int32 n = 0; n < NumNodes; ++n)
	{
		if (NodeToTemp[n] != INDEX_NONE) NodeToBone[n] = TempToFinal[NodeToTemp[n]];
	}

	RefSkeleton.Empty();
	{
		FReferenceSkeletonModifier Modifier(RefSkeleton, nullptr);
		for (const FVRoidBoneDef& B : Bones)
		{
			Modifier.Add(FMeshBoneInfo(B.Name, B.Name.ToString(), B.Parent), B.Local);
		}
	}

	RootBoneName = Bones[0].Name;
	HipsBoneName = (HipsNode != INDEX_NONE && NodeToBone[HipsNode] != INDEX_NONE) ? Bones[NodeToBone[HipsNode]].Name : NAME_None;
	return true;
}

bool FVRoidImportBuild::BuildGeometry(const FVRoidBuildOptions& Options, FString& OutError)
{
	Points.Reset();
	PointToOriginalMap.Reset();
	Influences.Reset();
	Wedges.Reset();
	Faces.Reset();
	Slots.Reset();
	Morphs.Reset();
	Bounds = FBox(ForceInit);
	bHasNormals = true;

	const TArray<FVRMNode>& Nodes = Model.Nodes;

	// --- Material slots, in material order
	TArray<int32> UsedMaterials;
	for (const FVRMNode& Node : Nodes)
	{
		if (!Model.Meshes.IsValidIndex(Node.Mesh)) continue;
		for (const FVRMPrimitive& P : Model.Meshes[Node.Mesh].Primitives)
		{
			UsedMaterials.AddUnique(Model.Materials.IsValidIndex(P.Material) ? P.Material : INDEX_NONE);
		}
	}
	UsedMaterials.Sort();
	TMap<int32, int32> MaterialToSlot;
	{
		TSet<FName> UsedNames;
		for (int32 Mat : UsedMaterials)
		{
			FString Name = Mat == INDEX_NONE ? FString(TEXT("Default")) : ObjectTools::SanitizeObjectName(Model.Materials[Mat].Name);
			if (Name.IsEmpty()) Name = FString::Printf(TEXT("Material_%d"), Mat);
			FName SlotName(*Name);
			int32 Suffix = 1;
			while (UsedNames.Contains(SlotName)) SlotName = FName(*FString::Printf(TEXT("%s_%d"), *Name, Suffix++));
			UsedNames.Add(SlotName);
			FVRoidSlotDef Slot;
			Slot.SlotName = SlotName;
			Slot.Material = Mat;
			MaterialToSlot.Add(Mat, Slots.Add(Slot));
		}
	}

	TMap<FString, int32> MorphLookup;

	for (int32 NodeIndex = 0; NodeIndex < Nodes.Num(); ++NodeIndex)
	{
		const FVRMNode& Node = Nodes[NodeIndex];
		if (!Model.Meshes.IsValidIndex(Node.Mesh)) continue;
		const FVRMMesh& Mesh = Model.Meshes[Node.Mesh];
		const FVRMSkin* Skin = Model.Skins.IsValidIndex(Node.Skin) ? &Model.Skins[Node.Skin] : nullptr;

		// Skin matrices (joint world * inverse bind). Identity for meshes exported at their bind pose.
		TArray<FMatrix> SkinMatrices;
		bool bIdentitySkin = true;
		if (Skin)
		{
			SkinMatrices.SetNum(Skin->Joints.Num());
			for (int32 j = 0; j < Skin->Joints.Num(); ++j)
			{
				const FMatrix JointWorld = Nodes.IsValidIndex(Skin->Joints[j]) ? Nodes[Skin->Joints[j]].World.ToMatrixWithScale() : FMatrix::Identity;
				SkinMatrices[j] = Skin->InverseBindMatrices[j] * JointWorld;
				if (!SkinMatrices[j].Equals(FMatrix::Identity, 1e-3f)) bIdentitySkin = false;
			}
		}
		const FMatrix NodeMatrix = Node.World.ToMatrixWithScale();
		const int32 RigidBone = NodeToBone.IsValidIndex(NodeIndex) && NodeToBone[NodeIndex] != INDEX_NONE ? NodeToBone[NodeIndex] : 0;

		for (const FVRMPrimitive& Prim : Mesh.Primitives)
		{
			const int32 NumVerts = Prim.Positions.Num();
			const int32 BasePoint = Points.Num();
			if (Prim.Normals.Num() != NumVerts) bHasNormals = false;

			TArray<FVector> NormalsUE;
			NormalsUE.SetNum(NumVerts);
			TArray<FMatrix> VertexMatrices; // only for non-rigid / non-identity skins
			const bool bNeedVertexMatrix = !Skin || !bIdentitySkin;
			if (bNeedVertexMatrix) VertexMatrices.SetNum(NumVerts);

			for (int32 v = 0; v < NumVerts; ++v)
			{
				// Gather (joint, weight)
				TArray<TPair<int32, float>, TInlineAllocator<8>> JointWeights;
				if (Skin)
				{
					auto Gather = [&](const TArray<FIntVector4>& J, const TArray<FVector4>& W)
					{
						if (!J.IsValidIndex(v) || !W.IsValidIndex(v)) return;
						for (int32 k = 0; k < 4; ++k)
						{
							const float Weight = W[v][k];
							const int32 Joint = J[v][k];
							if (Weight > 0.f && Skin->Joints.IsValidIndex(Joint)) JointWeights.Emplace(Joint, Weight);
						}
					};
					Gather(Prim.Joints0, Prim.Weights0);
					Gather(Prim.Joints1, Prim.Weights1);
				}

				FMatrix VertexMatrix = FMatrix::Identity;
				if (!Skin)
				{
					VertexMatrix = NodeMatrix;
				}
				else if (!bIdentitySkin && JointWeights.Num() > 0)
				{
					float Sum = 0.f;
					for (const auto& JW : JointWeights) Sum += JW.Value;
					FMatrix Blend;
					FMemory::Memzero(Blend);
					for (const auto& JW : JointWeights) Blend += SkinMatrices[JW.Key] * (JW.Value / Sum);
					VertexMatrix = Blend;
				}
				if (bNeedVertexMatrix) VertexMatrices[v] = VertexMatrix;

				const FVector PosGltf = VertexMatrix.TransformPosition(Prim.Positions[v]);
				const FVector NrmGltf = Prim.Normals.IsValidIndex(v) ? VertexMatrix.TransformVector(Prim.Normals[v]) : FVector::ZeroVector;

				const FVector PosUE = ConvertPosition(PosGltf);
				Points.Add(PosUE);
				PointToOriginalMap.Add(Points.Num() - 1);
				Bounds += PosUE;
				NormalsUE[v] = ConvertDirection(NrmGltf).GetSafeNormal();

				// Influences: merge per bone, keep the 8 strongest, normalize.
				TArray<TPair<int32, float>, TInlineAllocator<8>> BoneWeights;
				if (Skin)
				{
					for (const auto& JW : JointWeights)
					{
						const int32 BoneNode = Skin->Joints[JW.Key];
						const int32 Bone = NodeToBone.IsValidIndex(BoneNode) ? NodeToBone[BoneNode] : INDEX_NONE;
						if (Bone == INDEX_NONE) continue;
						bool bMerged = false;
						for (auto& BW : BoneWeights)
						{
							if (BW.Key == Bone) { BW.Value += JW.Value; bMerged = true; break; }
						}
						if (!bMerged) BoneWeights.Emplace(Bone, JW.Value);
					}
				}
				if (BoneWeights.Num() == 0)
				{
					BoneWeights.Emplace(RigidBone, 1.f);
				}
				BoneWeights.Sort([](const TPair<int32, float>& A, const TPair<int32, float>& B) { return A.Value > B.Value; });
				if (BoneWeights.Num() > 8) BoneWeights.SetNum(8);
				float Total = 0.f;
				for (const auto& BW : BoneWeights) Total += BW.Value;
				for (const auto& BW : BoneWeights)
				{
					SkeletalMeshImportData::FVertInfluence Influence;
					Influence.Weight = BW.Value / Total;
					Influence.VertIndex = BasePoint + v;
					Influence.BoneIndex = (FBoneIndexType)BW.Key;
					Influences.Add(Influence);
				}
			}

			// Faces / wedges
			const int32* SlotPtr = MaterialToSlot.Find(Model.Materials.IsValidIndex(Prim.Material) ? Prim.Material : INDEX_NONE);
			const int32 Slot = SlotPtr ? *SlotPtr : 0;
			for (int32 t = 0; t + 2 < Prim.Indices.Num(); t += 3)
			{
				const uint32 Idx[3] = { Prim.Indices[t], Prim.Indices[t + 1], Prim.Indices[t + 2] };
				if (Idx[0] >= (uint32)NumVerts || Idx[1] >= (uint32)NumVerts || Idx[2] >= (uint32)NumVerts) continue;
				if (Idx[0] == Idx[1] || Idx[1] == Idx[2] || Idx[0] == Idx[2]) continue;

				SkeletalMeshImportData::FMeshFace Face;
				FMemory::Memzero(Face);
				for (int32 k = 0; k < 3; ++k)
				{
					SkeletalMeshImportData::FMeshWedge Wedge;
					FMemory::Memzero(Wedge);
					Wedge.iVertex = BasePoint + Idx[k];
					Wedge.UVs[0] = Prim.UV0.IsValidIndex(Idx[k]) ? Prim.UV0[Idx[k]] : FVector2D::ZeroVector;
					Wedge.Color = FColor::White;
					Face.iWedge[k] = Wedges.Add(Wedge);
					Face.TangentZ[k] = NormalsUE[Idx[k]];
				}
				Face.MeshMaterialIndex = (uint16)Slot;
				Face.SmoothingGroups = 255;
				Faces.Add(Face);
			}

			// Morph targets
			if (Options.bImportMorphTargets)
			{
				for (int32 t = 0; t < Prim.MorphPositions.Num(); ++t)
				{
					const FString RawName = Mesh.TargetNames.IsValidIndex(t) ? Mesh.TargetNames[t] : FString::Printf(TEXT("%s_Morph%d"), *Mesh.Name, t);
					const FString Name = ObjectTools::SanitizeObjectName(RawName);
					const TArray<FVector>& DP = Prim.MorphPositions[t];
					const TArray<FVector>& DN = Prim.MorphNormals.IsValidIndex(t) ? Prim.MorphNormals[t] : TArray<FVector>();
					int32* Existing = MorphLookup.Find(Name);
					const int32 MorphIndex = Existing ? *Existing : MorphLookup.Add(Name, Morphs.AddDefaulted());
					FVRoidMorphDef& Morph = Morphs[MorphIndex];
					Morph.Name = Name;
					for (int32 v = 0; v < NumVerts; ++v)
					{
						FVector D = DP.IsValidIndex(v) ? DP[v] : FVector::ZeroVector;
						FVector N = DN.IsValidIndex(v) ? DN[v] : FVector::ZeroVector;
						if (D.IsNearlyZero(1e-7f) && N.IsNearlyZero(1e-7f)) continue;
						if (bNeedVertexMatrix)
						{
							D = VertexMatrices[v].TransformVector(D);
							N = VertexMatrices[v].TransformVector(N);
						}
						Morph.Points.Add(BasePoint + v);
						Morph.DeltaPositions.Add(ConvertPosition(D));
						Morph.DeltaNormals.Add(ConvertDirection(N));
					}
				}
			}
		}
	}


	if (Faces.Num() == 0)
	{
		OutError = TEXT("The model contains no triangles.");
		return false;
	}
	return true;
}

TSet<int32> FVRoidImportBuild::GatherRelevantBones(const TArray<int32>& SlotIndices) const
{
	TSet<int32> SlotSet(SlotIndices);
	TBitArray<> PointUsed(false, Points.Num());
	for (const SkeletalMeshImportData::FMeshFace& Face : Faces)
	{
		if (!SlotSet.Contains(Face.MeshMaterialIndex)) continue;
		for (int32 k = 0; k < 3; ++k)
		{
			PointUsed[Wedges[Face.iWedge[k]].iVertex] = true;
		}
	}
	TSet<int32> Result;
	for (const SkeletalMeshImportData::FVertInfluence& Inf : Influences)
	{
		if (Inf.Weight > 0.f && PointUsed[Inf.VertIndex]) Result.Add(Inf.BoneIndex);
	}
	const TArray<int32> Direct = Result.Array();
	for (int32 Bone : Direct)
	{
		for (int32 P = Bones[Bone].Parent; P != INDEX_NONE; P = Bones[P].Parent) Result.Add(P);
	}
	return Result;
}

UVRoidModelData* FVRoidImportBuild::CreateModelData(UObject* Outer, const TSet<int32>* RelevantBones) const
{
	UVRoidModelData* Data = NewObject<UVRoidModelData>(Outer, NAME_None, RF_Transactional);
	Data->ModelName = ModelName;
	Data->VRMSpecVersion = Model.SpecVersion;
	Data->Title = Model.Title;
	Data->Author = Model.Author;
	Data->RootBone = RootBoneName;
	Data->HipsBone = HipsBoneName;

	auto BoneOf = [this](int32 Node) -> int32 { return NodeToBone.IsValidIndex(Node) ? NodeToBone[Node] : INDEX_NONE; };
	auto BoneNameOf = [this, &BoneOf](int32 Node) -> FName { const int32 B = BoneOf(Node); return B != INDEX_NONE ? Bones[B].Name : NAME_None; };

	for (const auto& Pair : Model.Humanoid)
	{
		const FName BoneName = BoneNameOf(Pair.Value);
		if (!BoneName.IsNone()) Data->HumanoidBones.Add(FName(*Pair.Key), BoneName);
	}

	// Colliders (index aligned with the VRM file)
	for (const FVRMColliderRaw& C : Model.Colliders)
	{
		FVRoidSpringCollider& Out = Data->Colliders.AddDefaulted_GetRef();
		Out.BoneName = BoneNameOf(C.Node);
		// Collider offsets are in node local space; bone local frames are the converted node frames.
		Out.Offset = ConvertPosition(C.Offset);
		Out.Radius = C.Radius * 100.f;
		Out.bCapsule = C.bCapsule;
		Out.Tail = ConvertPosition(C.Tail);
	}
	for (const FVRMColliderGroupRaw& G : Model.ColliderGroups)
	{
		FVRoidSpringColliderGroup& Out = Data->ColliderGroups.AddDefaulted_GetRef();
		Out.Name = G.Name;
		Out.Colliders = G.Colliders;
	}

	// Springs
	for (const FVRMSpringRaw& S : Model.Springs)
	{
		FVRoidSpringChain Chain;
		Chain.Name = S.Name;
		Chain.CenterBone = BoneNameOf(S.Center);
		for (int32 G : S.ColliderGroups)
		{
			if (Model.ColliderGroups.IsValidIndex(G)) Chain.ColliderGroups.Add(G);
		}
		bool bKeep = RelevantBones == nullptr;
		for (const FVRMJointRaw& J : S.Joints)
		{
			const int32 Bone = BoneOf(J.Node);
			if (Bone == INDEX_NONE) continue;
			const FTransform& BoneWorld = Bones[Bone].World;
			const FVector Position = BoneWorld.GetLocation();

			FVector TailWorld = Position;
			const int32 TailBone = BoneOf(J.TailNode);
			if (TailBone != INDEX_NONE)
			{
				TailWorld = Bones[TailBone].World.GetLocation();
			}
			if (TailBone == INDEX_NONE || FVector::DistSquared(TailWorld, Position) < 1e-6f)
			{
				// UniVRM virtual tail: 7cm along parent -> bone
				const int32 ParentNode = Model.Nodes.IsValidIndex(J.Node) ? Model.Nodes[J.Node].Parent : INDEX_NONE;
				FVector Dir = ParentNode != INDEX_NONE ? (Position - NodeWorldUE(ParentNode).GetLocation()).GetSafeNormal() : FVector::ZeroVector;
				if (Dir.IsNearlyZero()) Dir = FVector(0, 0, -1);
				TailWorld = Position + Dir * 7.f;
			}

			FVRoidSpringJoint Out;
			Out.BoneName = Bones[Bone].Name;
			Out.TailOffset = BoneWorld.InverseTransformPosition(TailWorld);
			Out.HitRadius = J.HitRadius * 100.f;
			Out.Stiffness = J.Stiffness;
			Out.GravityPower = J.GravityPower;
			Out.GravityDir = ConvertDirection(J.GravityDir);
			Out.DragForce = J.DragForce;
			Chain.Joints.Add(Out);

			if (RelevantBones && RelevantBones->Contains(Bone)) bKeep = true;
		}
		if (bKeep && Chain.Joints.Num() > 0)
		{
			Data->Chains.Add(MoveTemp(Chain));
		}
	}

	// Expressions
	for (const FVRMExpressionRaw& E : Model.Expressions)
	{
		FVRoidExpression Out;
		Out.Name = FName(*E.Name);
		Out.Preset = E.Preset;
		Out.bIsBinary = E.bIsBinary;
		for (const FVRMExpressionRaw::FBind& B : E.Binds)
		{
			if (!Model.Meshes.IsValidIndex(B.Mesh) || !Model.Meshes[B.Mesh].TargetNames.IsValidIndex(B.Morph)) continue;
			FVRoidExpressionBind Bind;
			Bind.MorphTarget = FName(*ObjectTools::SanitizeObjectName(Model.Meshes[B.Mesh].TargetNames[B.Morph]));
			Bind.Weight = B.Weight;
			Out.Binds.Add(Bind);
		}
		Data->Expressions.Add(Out);
	}
	return Data;
}
