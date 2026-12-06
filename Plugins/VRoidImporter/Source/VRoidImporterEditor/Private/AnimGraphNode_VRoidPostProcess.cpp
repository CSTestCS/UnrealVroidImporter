#include "AnimGraphNode_VRoidPostProcess.h"

#define LOCTEXT_NAMESPACE "VRoidImporter"

FText UAnimGraphNode_VRoidPostProcess::GetNodeTitle(ENodeTitleType::Type TitleType) const
{
	return LOCTEXT("VRoidPostProcessTitle", "VRoid Post Process (Spring Bones)");
}

FText UAnimGraphNode_VRoidPostProcess::GetTooltipText() const
{
	return LOCTEXT("VRoidPostProcessTooltip",
		"Keeps the playing mesh's own bone lengths (animations only drive rotations) and simulates the VRM spring bones and colliders stored on the VRoid mesh.");
}

FString UAnimGraphNode_VRoidPostProcess::GetNodeCategory() const
{
	return TEXT("VRoid");
}

FLinearColor UAnimGraphNode_VRoidPostProcess::GetNodeTitleColor() const
{
	return FLinearColor(0.85f, 0.35f, 0.6f);
}

#undef LOCTEXT_NAMESPACE
