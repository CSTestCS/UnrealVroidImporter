#include "VRoidCharacter.h"
#include "VRoidModelData.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/CapsuleComponent.h"
#include "Engine/SkeletalMesh.h"

namespace
{
	const UVRoidModelData* GetData(const USkeletalMeshComponent* Component)
	{
		return Component && Component->SkeletalMesh
			? Cast<UVRoidModelData>(Component->SkeletalMesh->GetAssetUserDataOfClass(UVRoidModelData::StaticClass()))
			: nullptr;
	}
}

AVRoidCharacter::AVRoidCharacter(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	USkeletalMeshComponent* BaseMesh = GetMesh();
	if (BaseMesh && GetCapsuleComponent())
	{
		// Models face +Y like the UE4 mannequin; the importer adjusts the height to each model.
		BaseMesh->SetRelativeLocation_Direct(FVector(0.f, 0.f, -GetCapsuleComponent()->GetUnscaledCapsuleHalfHeight()));
		BaseMesh->SetRelativeRotation_Direct(FRotator(0.f, -90.f, 0.f));
		BaseMesh->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
		BaseMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		BaseMesh->SetGenerateOverlapEvents(false);
	}

	VRoidModel = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("VRoidModel"));
	VRoidModel->SetupAttachment(BaseMesh);
	VRoidModel->SetCollisionProfileName(TEXT("CharacterMesh"));
	VRoidModel->SetGenerateOverlapEvents(false);
	VRoidModel->bCastDynamicShadow = true;
}

void AVRoidCharacter::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	RefreshVRoidSetup();
}

void AVRoidCharacter::PostInitializeComponents()
{
	Super::PostInitializeComponents();
	RefreshVRoidSetup();
}

void AVRoidCharacter::RefreshVRoidSetup()
{
	USkeletalMeshComponent* BaseMesh = GetMesh();
	if (!BaseMesh || !VRoidModel)
	{
		return;
	}

	// The base must keep evaluating its pose while invisible, otherwise the model would freeze.
	BaseMesh->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
	BaseMesh->SetVisibility(!bHideBaseMesh, false);
	BaseMesh->SetCastShadow(!bHideBaseMesh);

	// The model reads the base's final pose, so the base has to be evaluated first.
	VRoidModel->AddTickPrerequisiteComponent(BaseMesh);

	// Split parts of the same model (e.g. <Model>_Armor) follow the model's final pose.
	const UVRoidModelData* ModelData = GetData(VRoidModel);
	TArray<USceneComponent*> Children;
	VRoidModel->GetChildrenComponents(true, Children);
	for (USceneComponent* Child : Children)
	{
		USkeletalMeshComponent* Part = Cast<USkeletalMeshComponent>(Child);
		const UVRoidModelData* PartData = GetData(Part);
		if (Part && PartData && ModelData && !PartData->bIsBaseModel && PartData->ModelName == ModelData->ModelName)
		{
			Part->SetMasterPoseComponent(VRoidModel);
		}
	}
}
