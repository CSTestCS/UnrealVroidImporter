#include "AnimGraphNode_VRoidRetargetFromBase.h"

#define LOCTEXT_NAMESPACE "VRoidImporter"

FText UAnimGraphNode_VRoidRetargetFromBase::GetNodeTitle(ENodeTitleType::Type TitleType) const
{
	return LOCTEXT("VRoidRetargetFromBaseTitle", "VRoid Retarget From Base");
}

FText UAnimGraphNode_VRoidRetargetFromBase::GetTooltipText() const
{
	return LOCTEXT("VRoidRetargetFromBaseTooltip", "Inherits the bone rotations of the base VRoid skeleton (from a base component on the same actor, or a base animation). Rotations are applied relative to each skeleton's own rest pose; bone offsets and scales stay this model's own, so different proportions are never stretched.");
}

FString UAnimGraphNode_VRoidRetargetFromBase::GetNodeCategory() const
{
	return TEXT("VRoid");
}

FLinearColor UAnimGraphNode_VRoidRetargetFromBase::GetNodeTitleColor() const
{
	return FLinearColor(0.35f, 0.55f, 0.9f);
}

#undef LOCTEXT_NAMESPACE
