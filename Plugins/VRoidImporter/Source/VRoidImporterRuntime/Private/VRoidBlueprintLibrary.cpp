#include "VRoidBlueprintLibrary.h"
#include "VRoidModelData.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimSequence.h"
#include "AnimNode_VRoidRetargetFromBase.h"
#include "UObject/UnrealType.h"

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

void UVRoidBlueprintLibrary::SetupVRoidModelOnBase(USkeletalMeshComponent* Model, USkeletalMeshComponent* BaseComponent, bool bHideBase)
{
	if (!Model || !BaseComponent || Model == BaseComponent)
	{
		return;
	}
	if (Model->GetAttachParent() != BaseComponent)
	{
		Model->AttachToComponent(BaseComponent, FAttachmentTransformRules::SnapToTargetNotIncludingScale);
	}
	// The base must keep evaluating its pose while invisible, otherwise the model would freeze.
	BaseComponent->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
	if (bHideBase)
	{
		BaseComponent->SetVisibility(false, false);
		BaseComponent->SetCastShadow(false);
	}
	Model->AddTickPrerequisiteComponent(BaseComponent);
}

namespace
{
	int32 SetBaseAnimationOn(UAnimInstance* Instance, UAnimSequence* Animation, bool bLoop, float PlayRate)
	{
		int32 Count = 0;
		if (!Instance)
		{
			return Count;
		}
		for (TFieldIterator<FStructProperty> It(Instance->GetClass()); It; ++It)
		{
			if (It->Struct && It->Struct->IsChildOf(FAnimNode_VRoidRetargetFromBase::StaticStruct()))
			{
				FAnimNode_VRoidRetargetFromBase* Node = It->ContainerPtrToValuePtr<FAnimNode_VRoidRetargetFromBase>(Instance);
				Node->SetBaseAnimation(Animation, bLoop, PlayRate, true);
				++Count;
			}
		}
		return Count;
	}
}

bool UVRoidBlueprintLibrary::SetVRoidBaseAnimation(USkeletalMeshComponent* Model, UAnimSequence* BaseAnimation, bool bLoop, float PlayRate)
{
	if (!Model)
	{
		return false;
	}
	const int32 Count = SetBaseAnimationOn(Model->GetPostProcessInstance(), BaseAnimation, bLoop, PlayRate)
		+ SetBaseAnimationOn(Model->GetAnimInstance(), BaseAnimation, bLoop, PlayRate);
	return Count > 0;
}
