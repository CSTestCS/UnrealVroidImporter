#pragma once

#include "CoreMinimal.h"
#include "AnimGraphNode_Base.h"
#include "AnimNode_VRoidPostProcess.h"
#include "AnimGraphNode_VRoidPostProcess.generated.h"

/** Editor node for FAnimNode_VRoidPostProcess (rotation-only retargeting + VRM spring bones). */
UCLASS()
class VROIDIMPORTEREDITOR_API UAnimGraphNode_VRoidPostProcess : public UAnimGraphNode_Base
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, Category = Settings)
	FAnimNode_VRoidPostProcess Node;

	virtual FText GetNodeTitle(ENodeTitleType::Type TitleType) const override;
	virtual FText GetTooltipText() const override;
	virtual FString GetNodeCategory() const override;
	virtual FLinearColor GetNodeTitleColor() const override;
};
