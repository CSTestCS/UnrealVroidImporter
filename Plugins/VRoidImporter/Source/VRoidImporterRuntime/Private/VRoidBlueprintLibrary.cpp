#include "VRoidBlueprintLibrary.h"
#include "VRoidModelData.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"

namespace
{
	const UVRoidModelData* FindData(USkeletalMeshComponent* Component)
	{
		if (!Component || !Component->SkeletalMesh)
		{
			return nullptr;
		}
		return Cast<UVRoidModelData>(Component->SkeletalMesh->GetAssetUserDataOfClass(UVRoidModelData::StaticClass()));
	}
}

UVRoidModelData* UVRoidBlueprintLibrary::GetVRoidModelData(USkeletalMesh* Mesh)
{
	return Mesh ? Cast<UVRoidModelData>(Mesh->GetAssetUserDataOfClass(UVRoidModelData::StaticClass())) : nullptr;
}

TArray<FName> UVRoidBlueprintLibrary::GetVRoidExpressionNames(USkeletalMeshComponent* Component)
{
	TArray<FName> Names;
	if (const UVRoidModelData* Data = FindData(Component))
	{
		for (const FVRoidExpression& E : Data->Expressions)
		{
			Names.Add(E.Name);
		}
	}
	return Names;
}

bool UVRoidBlueprintLibrary::SetVRoidExpression(USkeletalMeshComponent* Component, FName Expression, float Weight)
{
	const UVRoidModelData* Data = FindData(Component);
	if (!Data)
	{
		return false;
	}

	const FString Wanted = Expression.ToString();
	for (const FVRoidExpression& E : Data->Expressions)
	{
		if (E.Name.ToString().Equals(Wanted, ESearchCase::IgnoreCase) || E.Preset.Equals(Wanted, ESearchCase::IgnoreCase))
		{
			float Value = FMath::Clamp(Weight, 0.f, 1.f);
			if (E.bIsBinary)
			{
				Value = Value > 0.5f ? 1.f : 0.f;
			}
			for (const FVRoidExpressionBind& Bind : E.Binds)
			{
				Component->SetMorphTarget(Bind.MorphTarget, Value * Bind.Weight);
			}
			return true;
		}
	}
	return false;
}

void UVRoidBlueprintLibrary::ResetVRoidExpressions(USkeletalMeshComponent* Component)
{
	if (const UVRoidModelData* Data = FindData(Component))
	{
		for (const FVRoidExpression& E : Data->Expressions)
		{
			for (const FVRoidExpressionBind& Bind : E.Binds)
			{
				Component->SetMorphTarget(Bind.MorphTarget, 0.f);
			}
		}
	}
}

void UVRoidBlueprintLibrary::AttachVRoidPartsToBody(USkeletalMeshComponent* Body, const TArray<USkeletalMeshComponent*>& Parts)
{
	if (!Body)
	{
		return;
	}
	for (USkeletalMeshComponent* Part : Parts)
	{
		if (Part && Part != Body)
		{
			Part->SetMasterPoseComponent(Body);
		}
	}
}
