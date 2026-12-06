// VRoid Importer - GLB / glTF 2.0 + VRM 0.x / VRM 1.0 parser.
#include "VRMModel.h"
#include "VRoidImporterLog.h"
#include "Misc/FileHelper.h"
#include "Misc/Base64.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace VRMJson
{
	typedef TArray<TSharedPtr<FJsonValue>> FJsonArray;

	static TSharedPtr<FJsonObject> Obj(const TSharedPtr<FJsonObject>& O, const TCHAR* Key)
	{
		const TSharedPtr<FJsonObject>* Out = nullptr;
		if (O.IsValid() && O->TryGetObjectField(Key, Out) && Out)
		{
			return *Out;
		}
		return nullptr;
	}

	static const FJsonArray* Arr(const TSharedPtr<FJsonObject>& O, const TCHAR* Key)
	{
		const FJsonArray* Out = nullptr;
		if (O.IsValid() && O->TryGetArrayField(Key, Out))
		{
			return Out;
		}
		return nullptr;
	}

	static double Num(const TSharedPtr<FJsonObject>& O, const TCHAR* Key, double Default)
	{
		double Out = Default;
		if (O.IsValid() && O->TryGetNumberField(Key, Out))
		{
			return Out;
		}
		return Default;
	}

	static int32 Int(const TSharedPtr<FJsonObject>& O, const TCHAR* Key, int32 Default)
	{
		return (int32)Num(O, Key, (double)Default);
	}

	static bool Bool(const TSharedPtr<FJsonObject>& O, const TCHAR* Key, bool Default)
	{
		bool Out = Default;
		if (O.IsValid() && O->TryGetBoolField(Key, Out))
		{
			return Out;
		}
		return Default;
	}

	static FString Str(const TSharedPtr<FJsonObject>& O, const TCHAR* Key, const FString& Default = FString())
	{
		FString Out;
		if (O.IsValid() && O->TryGetStringField(Key, Out))
		{
			return Out;
		}
		return Default;
	}

	static TArray<double> Numbers(const TSharedPtr<FJsonObject>& O, const TCHAR* Key)
	{
		TArray<double> Out;
		if (const FJsonArray* A = Arr(O, Key))
		{
			for (const TSharedPtr<FJsonValue>& V : *A)
			{
				double D = 0;
				if (V.IsValid() && V->TryGetNumber(D))
				{
					Out.Add(D);
				}
			}
		}
		return Out;
	}

	static FVector Vec3(const TSharedPtr<FJsonObject>& O, const TCHAR* Key, const FVector& Default)
	{
		const TArray<double> N = Numbers(O, Key);
		return N.Num() >= 3 ? FVector(N[0], N[1], N[2]) : Default;
	}

	/** VRM 0.x stores vectors as {x, y, z} objects. */
	static FVector Vec3Obj(const TSharedPtr<FJsonObject>& O, const TCHAR* Key, const FVector& Default)
	{
		const TSharedPtr<FJsonObject> V = Obj(O, Key);
		if (!V.IsValid())
		{
			return Default;
		}
		return FVector(Num(V, TEXT("x"), Default.X), Num(V, TEXT("y"), Default.Y), Num(V, TEXT("z"), Default.Z));
	}

	static TArray<FString> Strings(const TSharedPtr<FJsonObject>& O, const TCHAR* Key)
	{
		TArray<FString> Out;
		if (const FJsonArray* A = Arr(O, Key))
		{
			for (const TSharedPtr<FJsonValue>& V : *A)
			{
				FString S;
				if (V.IsValid() && V->TryGetString(S))
				{
					Out.Add(S);
				}
			}
		}
		return Out;
	}

	static TSharedPtr<FJsonObject> At(const FJsonArray* A, int32 Index)
	{
		if (A && A->IsValidIndex(Index) && (*A)[Index].IsValid())
		{
			return (*A)[Index]->AsObject();
		}
		return nullptr;
	}

	static float SRGBToLinear(double C)
	{
		C = FMath::Clamp(C, 0.0, 1.0);
		return (float)(C <= 0.04045 ? C / 12.92 : FMath::Pow((float)((C + 0.055) / 1.055), 2.4f));
	}
}

using namespace VRMJson;

namespace
{
	int32 ComponentSize(int32 Type)
	{
		switch (Type)
		{
		case 5120: case 5121: return 1;
		case 5122: case 5123: return 2;
		case 5125: case 5126: return 4;
		default: return 0;
		}
	}

	int32 ComponentCount(const FString& Type)
	{
		if (Type == TEXT("SCALAR")) return 1;
		if (Type == TEXT("VEC2")) return 2;
		if (Type == TEXT("VEC3")) return 3;
		if (Type == TEXT("VEC4")) return 4;
		if (Type == TEXT("MAT2")) return 4;
		if (Type == TEXT("MAT3")) return 9;
		if (Type == TEXT("MAT4")) return 16;
		return 0;
	}

	double ReadComponent(const uint8* P, int32 Type, bool bNormalized)
	{
		switch (Type)
		{
		case 5120: { int8 V; FMemory::Memcpy(&V, P, 1); return bNormalized ? FMath::Max(V / 127.0, -1.0) : (double)V; }
		case 5121: { uint8 V = *P; return bNormalized ? V / 255.0 : (double)V; }
		case 5122: { int16 V; FMemory::Memcpy(&V, P, 2); return bNormalized ? FMath::Max(V / 32767.0, -1.0) : (double)V; }
		case 5123: { uint16 V; FMemory::Memcpy(&V, P, 2); return bNormalized ? V / 65535.0 : (double)V; }
		case 5125: { uint32 V; FMemory::Memcpy(&V, P, 4); return (double)V; }
		case 5126: { float V; FMemory::Memcpy(&V, P, 4); return (double)V; }
		default: return 0.0;
		}
	}

	class FGltfReader
	{
	public:
		TSharedPtr<FJsonObject> Root;
		TArray<TArray<uint8>> Buffers;

		bool GetView(int32 ViewIndex, const uint8*& OutData, int64& OutLength, int32& OutStride) const
		{
			const TSharedPtr<FJsonObject> View = At(Arr(Root, TEXT("bufferViews")), ViewIndex);
			if (!View.IsValid())
			{
				return false;
			}
			const int32 Buffer = Int(View, TEXT("buffer"), 0);
			if (!Buffers.IsValidIndex(Buffer))
			{
				return false;
			}
			const int64 Offset = (int64)Num(View, TEXT("byteOffset"), 0);
			OutLength = (int64)Num(View, TEXT("byteLength"), 0);
			OutStride = Int(View, TEXT("byteStride"), 0);
			if (Offset < 0 || Offset + OutLength > Buffers[Buffer].Num())
			{
				return false;
			}
			OutData = Buffers[Buffer].GetData() + Offset;
			return true;
		}

		bool ReadAccessor(int32 Index, TArray<double>& Out, int32& OutComponents) const
		{
			Out.Reset();
			OutComponents = 0;
			const TSharedPtr<FJsonObject> Acc = At(Arr(Root, TEXT("accessors")), Index);
			if (!Acc.IsValid())
			{
				return false;
			}
			const int32 Count = Int(Acc, TEXT("count"), 0);
			const int32 Type = Int(Acc, TEXT("componentType"), 5126);
			const int32 Comps = ComponentCount(Str(Acc, TEXT("type")));
			const bool bNormalized = Bool(Acc, TEXT("normalized"), false);
			const int32 CompSize = ComponentSize(Type);
			if (Count <= 0 || Comps <= 0 || CompSize <= 0)
			{
				return false;
			}
			OutComponents = Comps;
			Out.SetNumZeroed(Count * Comps);
			const int32 ElemSize = CompSize * Comps;

			const int32 ViewIndex = Int(Acc, TEXT("bufferView"), INDEX_NONE);
			if (ViewIndex != INDEX_NONE)
			{
				const uint8* Data = nullptr;
				int64 Length = 0;
				int32 Stride = 0;
				if (!GetView(ViewIndex, Data, Length, Stride))
				{
					return false;
				}
				const int64 Offset = (int64)Num(Acc, TEXT("byteOffset"), 0);
				if (Stride <= 0)
				{
					Stride = ElemSize;
				}
				if (Offset + (int64)Stride * (Count - 1) + ElemSize > Length)
				{
					return false;
				}
				for (int32 i = 0; i < Count; ++i)
				{
					const uint8* Elem = Data + Offset + (int64)i * Stride;
					for (int32 c = 0; c < Comps; ++c)
					{
						Out[i * Comps + c] = ReadComponent(Elem + c * CompSize, Type, bNormalized);
					}
				}
			}

			// Sparse accessors (frequently used for morph targets)
			const TSharedPtr<FJsonObject> Sparse = Obj(Acc, TEXT("sparse"));
			if (Sparse.IsValid())
			{
				const int32 SparseCount = Int(Sparse, TEXT("count"), 0);
				const TSharedPtr<FJsonObject> Indices = Obj(Sparse, TEXT("indices"));
				const TSharedPtr<FJsonObject> Values = Obj(Sparse, TEXT("values"));
				const uint8* IData = nullptr; int64 ILen = 0; int32 IStride = 0;
				const uint8* VData = nullptr; int64 VLen = 0; int32 VStride = 0;
				if (SparseCount > 0 && Indices.IsValid() && Values.IsValid() &&
					GetView(Int(Indices, TEXT("bufferView"), INDEX_NONE), IData, ILen, IStride) &&
					GetView(Int(Values, TEXT("bufferView"), INDEX_NONE), VData, VLen, VStride))
				{
					const int32 IType = Int(Indices, TEXT("componentType"), 5125);
					const int32 ISize = ComponentSize(IType);
					const int64 IOffset = (int64)Num(Indices, TEXT("byteOffset"), 0);
					const int64 VOffset = (int64)Num(Values, TEXT("byteOffset"), 0);
					if (ISize > 0 && IOffset + (int64)ISize * SparseCount <= ILen && VOffset + (int64)ElemSize * SparseCount <= VLen)
					{
						for (int32 k = 0; k < SparseCount; ++k)
						{
							const int32 Target = (int32)ReadComponent(IData + IOffset + (int64)k * ISize, IType, false);
							if (Target < 0 || Target >= Count)
							{
								continue;
							}
							for (int32 c = 0; c < Comps; ++c)
							{
								Out[Target * Comps + c] = ReadComponent(VData + VOffset + (int64)k * ElemSize + c * CompSize, Type, bNormalized);
							}
						}
					}
				}
			}
			return true;
		}

		bool ReadVec3(int32 Index, TArray<FVector>& Out) const
		{
			TArray<double> D; int32 C;
			if (!ReadAccessor(Index, D, C) || C < 3) return false;
			const int32 N = D.Num() / C;
			Out.SetNumUninitialized(N);
			for (int32 i = 0; i < N; ++i) Out[i] = FVector(D[i * C], D[i * C + 1], D[i * C + 2]);
			return true;
		}

		bool ReadVec2(int32 Index, TArray<FVector2D>& Out) const
		{
			TArray<double> D; int32 C;
			if (!ReadAccessor(Index, D, C) || C < 2) return false;
			const int32 N = D.Num() / C;
			Out.SetNumUninitialized(N);
			for (int32 i = 0; i < N; ++i) Out[i] = FVector2D(D[i * C], D[i * C + 1]);
			return true;
		}

		bool ReadVec4(int32 Index, TArray<FVector4>& Out) const
		{
			TArray<double> D; int32 C;
			if (!ReadAccessor(Index, D, C) || C < 4) return false;
			const int32 N = D.Num() / C;
			Out.SetNumUninitialized(N);
			for (int32 i = 0; i < N; ++i) Out[i] = FVector4(D[i * C], D[i * C + 1], D[i * C + 2], D[i * C + 3]);
			return true;
		}

		bool ReadInt4(int32 Index, TArray<FIntVector4>& Out) const
		{
			TArray<double> D; int32 C;
			if (!ReadAccessor(Index, D, C) || C < 4) return false;
			const int32 N = D.Num() / C;
			Out.SetNumUninitialized(N);
			for (int32 i = 0; i < N; ++i) Out[i] = FIntVector4((int32)D[i * C], (int32)D[i * C + 1], (int32)D[i * C + 2], (int32)D[i * C + 3]);
			return true;
		}

		bool ReadIndices(int32 Index, TArray<uint32>& Out) const
		{
			TArray<double> D; int32 C;
			if (!ReadAccessor(Index, D, C) || C != 1) return false;
			Out.SetNumUninitialized(D.Num());
			for (int32 i = 0; i < D.Num(); ++i) Out[i] = (uint32)D[i];
			return true;
		}

		bool ReadMatrices(int32 Index, TArray<FMatrix>& Out) const
		{
			TArray<double> D; int32 C;
			if (!ReadAccessor(Index, D, C) || C != 16) return false;
			const int32 N = D.Num() / 16;
			Out.SetNum(N);
			for (int32 m = 0; m < N; ++m)
			{
				// glTF is column-major with column vectors; loading it row by row gives Unreal's row-vector layout.
				for (int32 i = 0; i < 4; ++i)
				{
					for (int32 j = 0; j < 4; ++j)
					{
						Out[m].M[i][j] = (float)D[m * 16 + i * 4 + j];
					}
				}
			}
			return true;
		}

		int32 TextureToImage(int32 TextureIndex) const
		{
			const TSharedPtr<FJsonObject> Tex = At(Arr(Root, TEXT("textures")), TextureIndex);
			if (!Tex.IsValid())
			{
				return INDEX_NONE;
			}
			int32 Source = Int(Tex, TEXT("source"), INDEX_NONE);
			if (Source == INDEX_NONE)
			{
				// Some exporters put the image in an extension (e.g. KHR_texture_basisu / EXT_texture_webp)
				const TSharedPtr<FJsonObject> Ext = Obj(Tex, TEXT("extensions"));
				if (Ext.IsValid())
				{
					for (const auto& Pair : Ext->Values)
					{
						if (Pair.Value.IsValid() && Pair.Value->Type == EJson::Object)
						{
							Source = Int(Pair.Value->AsObject(), TEXT("source"), INDEX_NONE);
							if (Source != INDEX_NONE) break;
						}
					}
				}
			}
			return Source;
		}

		int32 TextureInfoImage(const TSharedPtr<FJsonObject>& Owner, const TCHAR* Key) const
		{
			const TSharedPtr<FJsonObject> Info = Obj(Owner, Key);
			if (!Info.IsValid())
			{
				return INDEX_NONE;
			}
			return TextureToImage(Int(Info, TEXT("index"), INDEX_NONE));
		}
	};

	FTransform ReadNodeTransform(const TSharedPtr<FJsonObject>& Node)
	{
		const TArray<double> M = Numbers(Node, TEXT("matrix"));
		if (M.Num() == 16)
		{
			FMatrix Mat;
			for (int32 i = 0; i < 4; ++i)
			{
				for (int32 j = 0; j < 4; ++j)
				{
					Mat.M[i][j] = (float)M[i * 4 + j];
				}
			}
			return FTransform(Mat);
		}
		const TArray<double> T = Numbers(Node, TEXT("translation"));
		const TArray<double> R = Numbers(Node, TEXT("rotation"));
		const TArray<double> S = Numbers(Node, TEXT("scale"));
		FTransform Out;
		if (T.Num() == 3) Out.SetTranslation(FVector(T[0], T[1], T[2]));
		if (R.Num() == 4) Out.SetRotation(FQuat(R[0], R[1], R[2], R[3]).GetNormalized());
		if (S.Num() == 3) Out.SetScale3D(FVector(S[0], S[1], S[2]));
		return Out;
	}
}

bool FVRMModel::LoadFromFile(const FString& Filename, FString& OutError)
{
	TArray<uint8> Bytes;
	if (!FFileHelper::LoadFileToArray(Bytes, *Filename))
	{
		OutError = FString::Printf(TEXT("Could not read file '%s'."), *Filename);
		return false;
	}
	return LoadFromMemory(Bytes, OutError);
}

bool FVRMModel::LoadFromMemory(const TArray<uint8>& Bytes, FString& OutError)
{
	*this = FVRMModel();

	// ---------------------------------------------------------------- GLB container
	if (Bytes.Num() < 20)
	{
		OutError = TEXT("File is too small to be a VRM/GLB file.");
		return false;
	}
	auto ReadU32 = [&Bytes](int64 Offset) -> uint32
	{
		uint32 V = 0;
		FMemory::Memcpy(&V, Bytes.GetData() + Offset, 4);
		return V;
	};
	if (ReadU32(0) != 0x46546C67u) // 'glTF'
	{
		OutError = TEXT("Not a binary glTF (.vrm) file: bad magic.");
		return false;
	}
	if (ReadU32(4) != 2)
	{
		OutError = TEXT("Only glTF 2.0 based VRM files are supported.");
		return false;
	}

	FGltfReader Reader;
	FString JsonText;
	TArray<uint8> BinChunk;
	int64 Offset = 12;
	const int64 Total = FMath::Min<int64>(ReadU32(8), Bytes.Num());
	while (Offset + 8 <= Total)
	{
		const uint32 ChunkLength = ReadU32(Offset);
		const uint32 ChunkType = ReadU32(Offset + 4);
		Offset += 8;
		if (Offset + ChunkLength > Total)
		{
			break;
		}
		if (ChunkType == 0x4E4F534Au) // JSON
		{
			FUTF8ToTCHAR Conv((const ANSICHAR*)(Bytes.GetData() + Offset), ChunkLength);
			JsonText = FString(Conv.Length(), Conv.Get());
		}
		else if (ChunkType == 0x004E4942u && BinChunk.Num() == 0) // BIN
		{
			BinChunk.Append(Bytes.GetData() + Offset, ChunkLength);
		}
		Offset += ChunkLength;
	}

	if (JsonText.IsEmpty())
	{
		OutError = TEXT("VRM file has no JSON chunk.");
		return false;
	}

	TSharedRef<TJsonReader<>> JsonReader = TJsonReaderFactory<>::Create(JsonText);
	if (!FJsonSerializer::Deserialize(JsonReader, Reader.Root) || !Reader.Root.IsValid())
	{
		OutError = TEXT("VRM file contains invalid JSON.");
		return false;
	}
	const TSharedPtr<FJsonObject>& Root = Reader.Root;

	// Buffers: buffer 0 without uri is the GLB BIN chunk, data: URIs are decoded.
	if (const FJsonArray* BufferArray = Arr(Root, TEXT("buffers")))
	{
		for (int32 i = 0; i < BufferArray->Num(); ++i)
		{
			const TSharedPtr<FJsonObject> B = At(BufferArray, i);
			const FString Uri = Str(B, TEXT("uri"));
			TArray<uint8>& Data = Reader.Buffers.AddDefaulted_GetRef();
			if (Uri.IsEmpty())
			{
				Data = BinChunk;
			}
			else if (Uri.StartsWith(TEXT("data:")))
			{
				int32 Comma = INDEX_NONE;
				if (Uri.FindChar(TEXT(','), Comma))
				{
					FBase64::Decode(Uri.Mid(Comma + 1), Data);
				}
			}
			else
			{
				UE_LOG(LogVRoidImporter, Warning, TEXT("External buffer '%s' is not supported in .vrm files."), *Uri);
			}
		}
	}

	// ---------------------------------------------------------------- Extensions
	const TSharedPtr<FJsonObject> Extensions = Obj(Root, TEXT("extensions"));
	const TSharedPtr<FJsonObject> Vrm0 = Obj(Extensions, TEXT("VRM"));
	const TSharedPtr<FJsonObject> Vrm1 = Obj(Extensions, TEXT("VRMC_vrm"));
	if (!Vrm0.IsValid() && !Vrm1.IsValid())
	{
		OutError = TEXT("The file is a glTF but has no VRM extension (VRM or VRMC_vrm).");
		return false;
	}
	SpecVersion = Vrm1.IsValid() ? 1 : 0;

	// ---------------------------------------------------------------- Nodes
	const FJsonArray* NodeArray = Arr(Root, TEXT("nodes"));
	if (!NodeArray || NodeArray->Num() == 0)
	{
		OutError = TEXT("VRM file has no nodes.");
		return false;
	}
	Nodes.SetNum(NodeArray->Num());
	for (int32 i = 0; i < Nodes.Num(); ++i)
	{
		const TSharedPtr<FJsonObject> N = At(NodeArray, i);
		FVRMNode& Node = Nodes[i];
		Node.Name = Str(N, TEXT("name"), FString::Printf(TEXT("Node_%d"), i));
		Node.Local = ReadNodeTransform(N);
		Node.Mesh = Int(N, TEXT("mesh"), INDEX_NONE);
		Node.Skin = Int(N, TEXT("skin"), INDEX_NONE);
		for (double C : Numbers(N, TEXT("children")))
		{
			Node.Children.Add((int32)C);
		}
	}
	for (int32 i = 0; i < Nodes.Num(); ++i)
	{
		for (int32 Child : Nodes[i].Children)
		{
			if (Nodes.IsValidIndex(Child) && Nodes[Child].Parent == INDEX_NONE && Child != i)
			{
				Nodes[Child].Parent = i;
			}
		}
	}
	// World transforms (parents first via recursion)
	{
		TArray<bool> Done;
		Done.Init(false, Nodes.Num());
		TFunction<void(int32)> Compute = [&](int32 Index)
		{
			if (Done[Index]) return;
			Done[Index] = true;
			FVRMNode& Node = Nodes[Index];
			if (Node.Parent != INDEX_NONE)
			{
				Compute(Node.Parent);
				Node.World = Node.Local * Nodes[Node.Parent].World;
			}
			else
			{
				Node.World = Node.Local;
			}
		};
		for (int32 i = 0; i < Nodes.Num(); ++i)
		{
			Compute(i);
		}
	}

	// Scene roots
	{
		const int32 SceneIndex = Int(Root, TEXT("scene"), 0);
		const TSharedPtr<FJsonObject> Scene = At(Arr(Root, TEXT("scenes")), SceneIndex);
		for (double R : Numbers(Scene, TEXT("nodes")))
		{
			if (Nodes.IsValidIndex((int32)R)) SceneRoots.Add((int32)R);
		}
		if (SceneRoots.Num() == 0)
		{
			for (int32 i = 0; i < Nodes.Num(); ++i)
			{
				if (Nodes[i].Parent == INDEX_NONE) SceneRoots.Add(i);
			}
		}
	}

	// ---------------------------------------------------------------- Skins
	if (const FJsonArray* SkinArray = Arr(Root, TEXT("skins")))
	{
		for (int32 i = 0; i < SkinArray->Num(); ++i)
		{
			const TSharedPtr<FJsonObject> S = At(SkinArray, i);
			FVRMSkin& Skin = Skins.AddDefaulted_GetRef();
			for (double J : Numbers(S, TEXT("joints")))
			{
				Skin.Joints.Add((int32)J);
			}
			const int32 Ibm = Int(S, TEXT("inverseBindMatrices"), INDEX_NONE);
			if (Ibm != INDEX_NONE)
			{
				Reader.ReadMatrices(Ibm, Skin.InverseBindMatrices);
			}
			if (Skin.InverseBindMatrices.Num() != Skin.Joints.Num())
			{
				// Missing IBMs: derive them from the node bind pose.
				Skin.InverseBindMatrices.SetNum(Skin.Joints.Num());
				for (int32 j = 0; j < Skin.Joints.Num(); ++j)
				{
					Skin.InverseBindMatrices[j] = Nodes.IsValidIndex(Skin.Joints[j])
						? Nodes[Skin.Joints[j]].World.ToMatrixWithScale().Inverse()
						: FMatrix::Identity;
				}
			}
		}
	}

	// ---------------------------------------------------------------- Meshes
	if (const FJsonArray* MeshArray = Arr(Root, TEXT("meshes")))
	{
		for (int32 m = 0; m < MeshArray->Num(); ++m)
		{
			const TSharedPtr<FJsonObject> MJ = At(MeshArray, m);
			FVRMMesh& Mesh = Meshes.AddDefaulted_GetRef();
			Mesh.Name = Str(MJ, TEXT("name"), FString::Printf(TEXT("Mesh_%d"), m));
			Mesh.TargetNames = Strings(Obj(MJ, TEXT("extras")), TEXT("targetNames"));

			const FJsonArray* PrimArray = Arr(MJ, TEXT("primitives"));
			if (!PrimArray) continue;

			int32 MaxTargets = 0;
			for (int32 p = 0; p < PrimArray->Num(); ++p)
			{
				const TSharedPtr<FJsonObject> PJ = At(PrimArray, p);
				const int32 Mode = Int(PJ, TEXT("mode"), 4);
				if (Mode != 4)
				{
					UE_LOG(LogVRoidImporter, Warning, TEXT("Mesh '%s' primitive %d uses mode %d; only triangle lists are imported."), *Mesh.Name, p, Mode);
					continue;
				}
				const TSharedPtr<FJsonObject> Attr = Obj(PJ, TEXT("attributes"));
				FVRMPrimitive Prim;
				if (!Reader.ReadVec3(Int(Attr, TEXT("POSITION"), INDEX_NONE), Prim.Positions))
				{
					continue;
				}
				Reader.ReadVec3(Int(Attr, TEXT("NORMAL"), INDEX_NONE), Prim.Normals);
				Reader.ReadVec2(Int(Attr, TEXT("TEXCOORD_0"), INDEX_NONE), Prim.UV0);
				Reader.ReadInt4(Int(Attr, TEXT("JOINTS_0"), INDEX_NONE), Prim.Joints0);
				Reader.ReadVec4(Int(Attr, TEXT("WEIGHTS_0"), INDEX_NONE), Prim.Weights0);
				Reader.ReadInt4(Int(Attr, TEXT("JOINTS_1"), INDEX_NONE), Prim.Joints1);
				Reader.ReadVec4(Int(Attr, TEXT("WEIGHTS_1"), INDEX_NONE), Prim.Weights1);
				const int32 IndicesAccessor = Int(PJ, TEXT("indices"), INDEX_NONE);
				if (IndicesAccessor == INDEX_NONE || !Reader.ReadIndices(IndicesAccessor, Prim.Indices))
				{
					Prim.Indices.SetNum(Prim.Positions.Num());
					for (int32 i = 0; i < Prim.Indices.Num(); ++i) Prim.Indices[i] = i;
				}
				Prim.Material = Int(PJ, TEXT("material"), INDEX_NONE);

				if (const FJsonArray* Targets = Arr(PJ, TEXT("targets")))
				{
					Prim.MorphPositions.SetNum(Targets->Num());
					Prim.MorphNormals.SetNum(Targets->Num());
					for (int32 t = 0; t < Targets->Num(); ++t)
					{
						const TSharedPtr<FJsonObject> TJ = At(Targets, t);
						Reader.ReadVec3(Int(TJ, TEXT("POSITION"), INDEX_NONE), Prim.MorphPositions[t]);
						Reader.ReadVec3(Int(TJ, TEXT("NORMAL"), INDEX_NONE), Prim.MorphNormals[t]);
					}
					MaxTargets = FMath::Max(MaxTargets, Targets->Num());
				}

				if (Mesh.TargetNames.Num() == 0)
				{
					Mesh.TargetNames = Strings(Obj(PJ, TEXT("extras")), TEXT("targetNames"));
				}
				Mesh.Primitives.Add(MoveTemp(Prim));
			}
			for (int32 t = Mesh.TargetNames.Num(); t < MaxTargets; ++t)
			{
				Mesh.TargetNames.Add(FString::Printf(TEXT("%s_Morph%d"), *Mesh.Name, t));
			}
		}
	}

	// ---------------------------------------------------------------- Images
	if (const FJsonArray* ImageArray = Arr(Root, TEXT("images")))
	{
		for (int32 i = 0; i < ImageArray->Num(); ++i)
		{
			const TSharedPtr<FJsonObject> IJ = At(ImageArray, i);
			FVRMImage& Image = Images.AddDefaulted_GetRef();
			Image.Name = Str(IJ, TEXT("name"), FString::Printf(TEXT("Image_%d"), i));
			Image.MimeType = Str(IJ, TEXT("mimeType"));
			const int32 View = Int(IJ, TEXT("bufferView"), INDEX_NONE);
			if (View != INDEX_NONE)
			{
				const uint8* Data = nullptr; int64 Length = 0; int32 Stride = 0;
				if (Reader.GetView(View, Data, Length, Stride))
				{
					Image.Data.Append(Data, (int32)Length);
				}
			}
			else
			{
				const FString Uri = Str(IJ, TEXT("uri"));
				int32 Comma = INDEX_NONE;
				if (Uri.StartsWith(TEXT("data:")) && Uri.FindChar(TEXT(','), Comma))
				{
					FBase64::Decode(Uri.Mid(Comma + 1), Image.Data);
				}
			}
		}
	}

	// ---------------------------------------------------------------- Materials
	const FJsonArray* MaterialArray = Arr(Root, TEXT("materials"));
	const FJsonArray* Vrm0MaterialProps = Arr(Vrm0, TEXT("materialProperties"));
	if (MaterialArray)
	{
		for (int32 i = 0; i < MaterialArray->Num(); ++i)
		{
			const TSharedPtr<FJsonObject> MJ = At(MaterialArray, i);
			FVRMMaterial& Mat = Materials.AddDefaulted_GetRef();
			Mat.Name = Str(MJ, TEXT("name"), FString::Printf(TEXT("Material_%d"), i));

			const TSharedPtr<FJsonObject> Pbr = Obj(MJ, TEXT("pbrMetallicRoughness"));
			const TArray<double> BaseFactor = Numbers(Pbr, TEXT("baseColorFactor"));
			if (BaseFactor.Num() == 4)
			{
				Mat.BaseColor = FLinearColor(BaseFactor[0], BaseFactor[1], BaseFactor[2], BaseFactor[3]);
			}
			Mat.BaseColorImage = Reader.TextureInfoImage(Pbr, TEXT("baseColorTexture"));
			Mat.Metallic = (float)Num(Pbr, TEXT("metallicFactor"), 0.0);
			Mat.Roughness = (float)Num(Pbr, TEXT("roughnessFactor"), 0.9);

			Mat.NormalImage = Reader.TextureInfoImage(MJ, TEXT("normalTexture"));
			Mat.NormalScale = (float)Num(Obj(MJ, TEXT("normalTexture")), TEXT("scale"), 1.0);

			const TArray<double> Emissive = Numbers(MJ, TEXT("emissiveFactor"));
			if (Emissive.Num() == 3)
			{
				Mat.EmissiveColor = FLinearColor(Emissive[0], Emissive[1], Emissive[2], 1.f);
			}
			Mat.EmissiveImage = Reader.TextureInfoImage(MJ, TEXT("emissiveTexture"));

			const FString AlphaMode = Str(MJ, TEXT("alphaMode"), TEXT("OPAQUE"));
			Mat.AlphaMode = AlphaMode == TEXT("MASK") ? EVRMAlphaMode::Mask : (AlphaMode == TEXT("BLEND") ? EVRMAlphaMode::Blend : EVRMAlphaMode::Opaque);
			Mat.AlphaCutoff = (float)Num(MJ, TEXT("alphaCutoff"), 0.5);
			Mat.bDoubleSided = Bool(MJ, TEXT("doubleSided"), false);

			const TSharedPtr<FJsonObject> MatExt = Obj(MJ, TEXT("extensions"));
			if (Obj(MatExt, TEXT("KHR_materials_unlit")).IsValid())
			{
				Mat.bUnlit = true;
			}
			if (const TSharedPtr<FJsonObject> Strength = Obj(MatExt, TEXT("KHR_materials_emissive_strength")))
			{
				const float S = (float)Num(Strength, TEXT("emissiveStrength"), 1.0);
				Mat.EmissiveColor.R *= S; Mat.EmissiveColor.G *= S; Mat.EmissiveColor.B *= S;
			}

			// VRM 1.0 MToon
			if (const TSharedPtr<FJsonObject> MToon = Obj(MatExt, TEXT("VRMC_materials_mtoon")))
			{
				Mat.bMToon = true;
				Mat.bUnlit = false;
				const TArray<double> Shade = Numbers(MToon, TEXT("shadeColorFactor"));
				if (Shade.Num() >= 3)
				{
					Mat.ShadeColor = FLinearColor(Shade[0], Shade[1], Shade[2], 1.f);
				}
				Mat.ShadeImage = Reader.TextureInfoImage(MToon, TEXT("shadeMultiplyTexture"));
			}
		}
	}

	// VRM 0.x MToon properties (matched by name, falling back to index)
	if (Vrm0MaterialProps)
	{
		for (int32 p = 0; p < Vrm0MaterialProps->Num(); ++p)
		{
			const TSharedPtr<FJsonObject> Props = At(Vrm0MaterialProps, p);
			const FString PropName = Str(Props, TEXT("name"));
			int32 Target = Materials.IndexOfByPredicate([&PropName](const FVRMMaterial& M) { return M.Name == PropName; });
			if (Target == INDEX_NONE)
			{
				Target = p;
			}
			if (!Materials.IsValidIndex(Target))
			{
				continue;
			}
			FVRMMaterial& Mat = Materials[Target];
			const FString Shader = Str(Props, TEXT("shader"));
			if (Shader.Contains(TEXT("MToon")))
			{
				Mat.bMToon = true;
				Mat.bUnlit = false;
			}
			else if (Shader.Contains(TEXT("Unlit")))
			{
				Mat.bUnlit = true;
			}

			const TSharedPtr<FJsonObject> Vectors = Obj(Props, TEXT("vectorProperties"));
			const TArray<double> ShadeColor = Numbers(Vectors, TEXT("_ShadeColor"));
			if (ShadeColor.Num() >= 3)
			{
				// Unity material colours are stored in sRGB.
				Mat.ShadeColor = FLinearColor(SRGBToLinear(ShadeColor[0]), SRGBToLinear(ShadeColor[1]), SRGBToLinear(ShadeColor[2]), 1.f);
			}

			const TSharedPtr<FJsonObject> TexProps = Obj(Props, TEXT("textureProperties"));
			auto TexProp = [&](const TCHAR* Key) -> int32
			{
				const int32 TexIndex = Int(TexProps, Key, INDEX_NONE);
				return TexIndex != INDEX_NONE ? Reader.TextureToImage(TexIndex) : INDEX_NONE;
			};
			if (Mat.BaseColorImage == INDEX_NONE) Mat.BaseColorImage = TexProp(TEXT("_MainTex"));
			if (Mat.ShadeImage == INDEX_NONE) Mat.ShadeImage = TexProp(TEXT("_ShadeTexture"));
			if (Mat.NormalImage == INDEX_NONE) Mat.NormalImage = TexProp(TEXT("_BumpMap"));
			if (Mat.EmissiveImage == INDEX_NONE) Mat.EmissiveImage = TexProp(TEXT("_EmissionMap"));

			const TSharedPtr<FJsonObject> Floats = Obj(Props, TEXT("floatProperties"));
			if (Floats.IsValid())
			{
				double V;
				if (Floats->TryGetNumberField(TEXT("_BumpScale"), V)) Mat.NormalScale = (float)V;
				if (Floats->TryGetNumberField(TEXT("_Cutoff"), V)) Mat.AlphaCutoff = (float)V;
				if (Floats->TryGetNumberField(TEXT("_CullMode"), V)) Mat.bDoubleSided = FMath::RoundToInt(V) == 0;
				if (Floats->TryGetNumberField(TEXT("_BlendMode"), V))
				{
					const int32 Blend = FMath::RoundToInt(V);
					Mat.AlphaMode = Blend == 0 ? EVRMAlphaMode::Opaque : (Blend == 1 ? EVRMAlphaMode::Mask : EVRMAlphaMode::Blend);
				}
			}
		}
	}

	for (const FVRMMaterial& Mat : Materials)
	{
		if (Mat.NormalImage != INDEX_NONE)
		{
			NormalMapImages.Add(Mat.NormalImage);
		}
	}

	// ---------------------------------------------------------------- Meta + humanoid
	if (Vrm1.IsValid())
	{
		const TSharedPtr<FJsonObject> Meta = Obj(Vrm1, TEXT("meta"));
		Title = Str(Meta, TEXT("name"));
		Version = Str(Meta, TEXT("version"));
		const TArray<FString> Authors = Strings(Meta, TEXT("authors"));
		Author = FString::Join(Authors, TEXT(", "));

		const TSharedPtr<FJsonObject> HumanBones = Obj(Obj(Vrm1, TEXT("humanoid")), TEXT("humanBones"));
		if (HumanBones.IsValid())
		{
			for (const auto& Pair : HumanBones->Values)
			{
				if (Pair.Value.IsValid() && Pair.Value->Type == EJson::Object)
				{
					const int32 Node = Int(Pair.Value->AsObject(), TEXT("node"), INDEX_NONE);
					if (Nodes.IsValidIndex(Node)) Humanoid.Add(Pair.Key, Node);
				}
			}
		}
	}
	else
	{
		const TSharedPtr<FJsonObject> Meta = Obj(Vrm0, TEXT("meta"));
		Title = Str(Meta, TEXT("title"));
		Author = Str(Meta, TEXT("author"));
		Version = Str(Meta, TEXT("version"));
		if (const FJsonArray* Bones = Arr(Obj(Vrm0, TEXT("humanoid")), TEXT("humanBones")))
		{
			for (const TSharedPtr<FJsonValue>& V : *Bones)
			{
				const TSharedPtr<FJsonObject> B = V.IsValid() ? V->AsObject() : nullptr;
				const FString BoneName = Str(B, TEXT("bone"));
				const int32 Node = Int(B, TEXT("node"), INDEX_NONE);
				if (!BoneName.IsEmpty() && Nodes.IsValidIndex(Node)) Humanoid.Add(BoneName, Node);
			}
		}
	}

	// ---------------------------------------------------------------- Spring bones
	if (Vrm1.IsValid())
	{
		const TSharedPtr<FJsonObject> Spring = Obj(Extensions, TEXT("VRMC_springBone"));
		if (const FJsonArray* ColliderArray = Arr(Spring, TEXT("colliders")))
		{
			for (int32 i = 0; i < ColliderArray->Num(); ++i)
			{
				const TSharedPtr<FJsonObject> CJ = At(ColliderArray, i);
				FVRMColliderRaw& C = Colliders.AddDefaulted_GetRef();
				C.Node = Int(CJ, TEXT("node"), INDEX_NONE);
				const TSharedPtr<FJsonObject> Shape = Obj(CJ, TEXT("shape"));
				// Extended colliders (VRMC_springBone_extended_collider) fall back to their basic shape.
				if (const TSharedPtr<FJsonObject> Sphere = Obj(Shape, TEXT("sphere")))
				{
					C.Offset = Vec3(Sphere, TEXT("offset"), FVector::ZeroVector);
					C.Radius = (float)Num(Sphere, TEXT("radius"), 0.0);
				}
				else if (const TSharedPtr<FJsonObject> Capsule = Obj(Shape, TEXT("capsule")))
				{
					C.bCapsule = true;
					C.Offset = Vec3(Capsule, TEXT("offset"), FVector::ZeroVector);
					C.Radius = (float)Num(Capsule, TEXT("radius"), 0.0);
					C.Tail = Vec3(Capsule, TEXT("tail"), C.Offset);
				}
			}
		}
		if (const FJsonArray* GroupArray = Arr(Spring, TEXT("colliderGroups")))
		{
			for (int32 i = 0; i < GroupArray->Num(); ++i)
			{
				const TSharedPtr<FJsonObject> GJ = At(GroupArray, i);
				FVRMColliderGroupRaw& G = ColliderGroups.AddDefaulted_GetRef();
				G.Name = Str(GJ, TEXT("name"), FString::Printf(TEXT("ColliderGroup_%d"), i));
				for (double C : Numbers(GJ, TEXT("colliders")))
				{
					if (Colliders.IsValidIndex((int32)C)) G.Colliders.Add((int32)C);
				}
			}
		}
		if (const FJsonArray* SpringArray = Arr(Spring, TEXT("springs")))
		{
			for (int32 i = 0; i < SpringArray->Num(); ++i)
			{
				const TSharedPtr<FJsonObject> SJ = At(SpringArray, i);
				FVRMSpringRaw S;
				S.Name = Str(SJ, TEXT("name"), FString::Printf(TEXT("Spring_%d"), i));
				S.Center = Int(SJ, TEXT("center"), INDEX_NONE);
				for (double G : Numbers(SJ, TEXT("colliderGroups")))
				{
					S.ColliderGroups.Add((int32)G);
				}
				const FJsonArray* JointArray = Arr(SJ, TEXT("joints"));
				const int32 NumJoints = JointArray ? JointArray->Num() : 0;
				// VRM 1.0: every joint uses the next joint as its tail; the last joint only marks the tail.
				// A spring with a single joint gets the UniVRM 7cm virtual tail.
				for (int32 j = 0; j < NumJoints; ++j)
				{
					if (j == NumJoints - 1 && NumJoints > 1)
					{
						break;
					}
					const TSharedPtr<FJsonObject> JJ = At(JointArray, j);
					FVRMJointRaw J;
					J.Node = Int(JJ, TEXT("node"), INDEX_NONE);
					J.TailNode = (j + 1 < NumJoints) ? Int(At(JointArray, j + 1), TEXT("node"), INDEX_NONE) : INDEX_NONE;
					J.HitRadius = (float)Num(JJ, TEXT("hitRadius"), 0.0);
					J.Stiffness = (float)Num(JJ, TEXT("stiffness"), 1.0);
					J.GravityPower = (float)Num(JJ, TEXT("gravityPower"), 0.0);
					J.GravityDir = Vec3(JJ, TEXT("gravityDir"), FVector(0, -1, 0));
					J.DragForce = (float)Num(JJ, TEXT("dragForce"), 0.5);
					if (Nodes.IsValidIndex(J.Node)) S.Joints.Add(J);
				}
				if (S.Joints.Num() > 0) Springs.Add(MoveTemp(S));
			}
		}
	}
	else
	{
		const TSharedPtr<FJsonObject> Secondary = Obj(Vrm0, TEXT("secondaryAnimation"));
		if (const FJsonArray* GroupArray = Arr(Secondary, TEXT("colliderGroups")))
		{
			for (int32 i = 0; i < GroupArray->Num(); ++i)
			{
				const TSharedPtr<FJsonObject> GJ = At(GroupArray, i);
				FVRMColliderGroupRaw& G = ColliderGroups.AddDefaulted_GetRef();
				const int32 Node = Int(GJ, TEXT("node"), INDEX_NONE);
				G.Name = Nodes.IsValidIndex(Node) ? Nodes[Node].Name : FString::Printf(TEXT("ColliderGroup_%d"), i);
				if (const FJsonArray* CA = Arr(GJ, TEXT("colliders")))
				{
					for (const TSharedPtr<FJsonValue>& V : *CA)
					{
						const TSharedPtr<FJsonObject> CJ = V.IsValid() ? V->AsObject() : nullptr;
						FVRMColliderRaw C;
						C.Node = Node;
						C.Offset = Vec3Obj(CJ, TEXT("offset"), FVector::ZeroVector);
						C.Radius = (float)Num(CJ, TEXT("radius"), 0.0);
						G.Colliders.Add(Colliders.Add(C));
					}
				}
			}
		}
		if (const FJsonArray* BoneGroups = Arr(Secondary, TEXT("boneGroups")))
		{
			for (int32 i = 0; i < BoneGroups->Num(); ++i)
			{
				const TSharedPtr<FJsonObject> BG = At(BoneGroups, i);
				FVRMSpringRaw S;
				S.Name = Str(BG, TEXT("comment"), FString::Printf(TEXT("BoneGroup_%d"), i));
				if (S.Name.IsEmpty()) S.Name = FString::Printf(TEXT("BoneGroup_%d"), i);
				S.Center = Int(BG, TEXT("center"), INDEX_NONE);
				for (double G : Numbers(BG, TEXT("colliderGroups")))
				{
					S.ColliderGroups.Add((int32)G);
				}
				FVRMJointRaw Params;
				Params.Stiffness = (float)Num(BG, TEXT("stiffiness"), Num(BG, TEXT("stiffness"), 1.0)); // sic: VRM 0.x key
				Params.GravityPower = (float)Num(BG, TEXT("gravityPower"), 0.0);
				Params.GravityDir = Vec3Obj(BG, TEXT("gravityDir"), FVector(0, -1, 0));
				Params.DragForce = (float)Num(BG, TEXT("dragForce"), 0.4);
				Params.HitRadius = (float)Num(BG, TEXT("hitRadius"), 0.02);

				// UniVRM 0.x: every transform under each root becomes a joint whose tail is its first child
				// (or a virtual 7cm tail for leaves), processed depth first.
				TFunction<void(int32)> AddRecursive = [&](int32 NodeIndex)
				{
					if (!Nodes.IsValidIndex(NodeIndex)) return;
					FVRMJointRaw J = Params;
					J.Node = NodeIndex;
					J.TailNode = Nodes[NodeIndex].Children.Num() > 0 ? Nodes[NodeIndex].Children[0] : INDEX_NONE;
					S.Joints.Add(J);
					for (int32 Child : Nodes[NodeIndex].Children)
					{
						AddRecursive(Child);
					}
				};
				for (double RootNode : Numbers(BG, TEXT("bones")))
				{
					AddRecursive((int32)RootNode);
				}
				if (S.Joints.Num() > 0) Springs.Add(MoveTemp(S));
			}
		}
	}

	// ---------------------------------------------------------------- Expressions
	if (Vrm1.IsValid())
	{
		const TSharedPtr<FJsonObject> Expr = Obj(Vrm1, TEXT("expressions"));
		auto ReadGroup = [&](const TSharedPtr<FJsonObject>& Group, bool bPreset)
		{
			if (!Group.IsValid()) return;
			for (const auto& Pair : Group->Values)
			{
				const TSharedPtr<FJsonObject> EJ = Pair.Value.IsValid() ? Pair.Value->AsObject() : nullptr;
				if (!EJ.IsValid()) continue;
				FVRMExpressionRaw E;
				E.Name = Pair.Key;
				E.Preset = bPreset ? Pair.Key : FString();
				E.bIsBinary = Bool(EJ, TEXT("isBinary"), false);
				if (const FJsonArray* Binds = Arr(EJ, TEXT("morphTargetBinds")))
				{
					for (const TSharedPtr<FJsonValue>& V : *Binds)
					{
						const TSharedPtr<FJsonObject> BJ = V.IsValid() ? V->AsObject() : nullptr;
						const int32 Node = Int(BJ, TEXT("node"), INDEX_NONE);
						FVRMExpressionRaw::FBind B;
						B.Mesh = Nodes.IsValidIndex(Node) ? Nodes[Node].Mesh : INDEX_NONE;
						B.Morph = Int(BJ, TEXT("index"), INDEX_NONE);
						B.Weight = (float)Num(BJ, TEXT("weight"), 1.0);
						if (B.Mesh != INDEX_NONE && B.Morph != INDEX_NONE) E.Binds.Add(B);
					}
				}
				Expressions.Add(MoveTemp(E));
			}
		};
		ReadGroup(Obj(Expr, TEXT("preset")), true);
		ReadGroup(Obj(Expr, TEXT("custom")), false);
	}
	else if (const FJsonArray* Groups = Arr(Obj(Vrm0, TEXT("blendShapeMaster")), TEXT("blendShapeGroups")))
	{
		for (const TSharedPtr<FJsonValue>& V : *Groups)
		{
			const TSharedPtr<FJsonObject> GJ = V.IsValid() ? V->AsObject() : nullptr;
			if (!GJ.IsValid()) continue;
			FVRMExpressionRaw E;
			E.Name = Str(GJ, TEXT("name"));
			E.Preset = Str(GJ, TEXT("presetName"));
			if (E.Name.IsEmpty()) E.Name = E.Preset;
			E.bIsBinary = Bool(GJ, TEXT("isBinary"), false);
			if (const FJsonArray* Binds = Arr(GJ, TEXT("binds")))
			{
				for (const TSharedPtr<FJsonValue>& BV : *Binds)
				{
					const TSharedPtr<FJsonObject> BJ = BV.IsValid() ? BV->AsObject() : nullptr;
					FVRMExpressionRaw::FBind B;
					B.Mesh = Int(BJ, TEXT("mesh"), INDEX_NONE);
					B.Morph = Int(BJ, TEXT("index"), INDEX_NONE);
					B.Weight = (float)(Num(BJ, TEXT("weight"), 100.0) / 100.0); // VRM 0.x weights are 0..100
					if (B.Mesh != INDEX_NONE && B.Morph != INDEX_NONE) E.Binds.Add(B);
				}
			}
			if (!E.Name.IsEmpty()) Expressions.Add(MoveTemp(E));
		}
	}

	if (Meshes.Num() == 0)
	{
		OutError = TEXT("VRM file contains no meshes.");
		return false;
	}
	return true;
}
