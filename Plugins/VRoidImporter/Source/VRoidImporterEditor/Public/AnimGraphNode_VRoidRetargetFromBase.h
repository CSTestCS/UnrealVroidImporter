#pragma once

#include "CoreMinimal.h"
#include "AnimGraphNode_Base.h"
#include "AnimNode_VRoidRetargetFromBase.h"
#include "AnimGraphNode_VRoidRetargetFromBase.generated.h"

/** Editor node for FAnimNode_VRoidRetargetFromBase. */
UCLASS()
class VROIDIMPORTEREDITOR_API UAnimGraphNode_VRoidRetargetFromBase : public UAnimGraphNode_Base
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, Category = Settings)
	FAnimNode_VRoidRetargetFromBase Node;

	virtual FText GetNodeTitle(ENodeTitleType::Type TitleType) const override;
	virtual FText GetTooltipText() const override;
	virtual FString GetNodeCategory() const override;
	virtual FLinearColor GetNodeTitleColor() const override;
};
