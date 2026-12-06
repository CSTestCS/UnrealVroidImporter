#include "AnimGraphNode_VRoidSpringBones.h"

#define LOCTEXT_NAMESPACE "VRoidImporter"

FText UAnimGraphNode_VRoidSpringBones::GetNodeTitle(ENodeTitleType::Type TitleType) const
{
	return LOCTEXT("VRoidSpringBonesTitle", "VRoid Spring Bones");
}

FText UAnimGraphNode_VRoidSpringBones::GetTooltipText() const
{
	return LOCTEXT("VRoidSpringBonesTooltip", "Simulates the VRM spring bones and colliders stored on the VRoid mesh with the same algorithm as UniVRM.");
}

FString UAnimGraphNode_VRoidSpringBones::GetNodeCategory() const
{
	return TEXT("VRoid");
}

FLinearColor UAnimGraphNode_VRoidSpringBones::GetNodeTitleColor() const
{
	return FLinearColor(0.85f, 0.35f, 0.6f);
}

#undef LOCTEXT_NAMESPACE
