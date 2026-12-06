// VRoid Importer - 3D preview used in the import dialog.
#pragma once

#include "CoreMinimal.h"
#include "SEditorViewport.h"
#include "EditorViewportClient.h"

class FAdvancedPreviewScene;
class USkeletalMesh;
class USkeletalMeshComponent;

class FVRoidPreviewViewportClient : public FEditorViewportClient
{
public:
	FVRoidPreviewViewportClient(FAdvancedPreviewScene* InPreviewScene, const TSharedRef<SEditorViewport>& InViewport);

	virtual void Tick(float DeltaSeconds) override;
	virtual FLinearColor GetBackgroundColor() const override { return FLinearColor(0.04f, 0.04f, 0.05f); }

	void FocusOn(const FBoxSphereBounds& Bounds);
};

class SVRoidPreviewViewport : public SEditorViewport
{
public:
	SLATE_BEGIN_ARGS(SVRoidPreviewViewport) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	virtual ~SVRoidPreviewViewport() override;

	void SetPreviewMesh(USkeletalMesh* Mesh);
	USkeletalMeshComponent* GetPreviewComponent() const { return PreviewComponent; }

protected:
	virtual TSharedRef<FEditorViewportClient> MakeEditorViewportClient() override;
	virtual TSharedPtr<SWidget> MakeViewportToolbar() override { return nullptr; }

private:
	TSharedPtr<FAdvancedPreviewScene> PreviewScene;
	TSharedPtr<FVRoidPreviewViewportClient> ViewportClient;
	USkeletalMeshComponent* PreviewComponent = nullptr;
};
