#pragma once

#include "CoreMinimal.h"
#include "AnimGraphNode_Base.h"
#include "AnimNode_VRoidSpringBones.h"
#include "AnimGraphNode_VRoidSpringBones.generated.h"

/** Editor node for FAnimNode_VRoidSpringBones. */
UCLASS()
class VROIDIMPORTEREDITOR_API UAnimGraphNode_VRoidSpringBones : public UAnimGraphNode_Base
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, Category = Settings)
	FAnimNode_VRoidSpringBones Node;

	virtual FText GetNodeTitle(ENodeTitleType::Type TitleType) const override;
	virtual FText GetTooltipText() const override;
	virtual FString GetNodeCategory() const override;
	virtual FLinearColor GetNodeTitleColor() const override;
};
