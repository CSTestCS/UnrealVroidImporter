#include "SVRoidPreviewViewport.h"
#include "AdvancedPreviewScene.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"

FVRoidPreviewViewportClient::FVRoidPreviewViewportClient(FAdvancedPreviewScene* InPreviewScene, const TSharedRef<SEditorViewport>& InViewport)
	: FEditorViewportClient(nullptr, InPreviewScene, InViewport)
{
	SetRealtime(true);
	SetViewMode(VMI_Lit);
	EngineShowFlags.SetSelectionOutline(false);
	EngineShowFlags.SetGrid(false);
	DrawHelper.bDrawGrid = false;
	DrawHelper.bDrawPivot = false;
	bSetListenerPosition = false;
	SetViewLocation(FVector(0.f, 300.f, 90.f));
	SetViewRotation(FRotator(-5.f, -90.f, 0.f));
}

void FVRoidPreviewViewportClient::Tick(float DeltaSeconds)
{
	FEditorViewportClient::Tick(DeltaSeconds);
	if (PreviewScene && DeltaSeconds > 0.f)
	{
		PreviewScene->GetWorld()->Tick(LEVELTICK_All, DeltaSeconds);
	}
}

void FVRoidPreviewViewportClient::FocusOn(const FBoxSphereBounds& Bounds)
{
	const FVector Target = Bounds.Origin;
	const float Distance = FMath::Max(Bounds.SphereRadius * 2.4f, 50.f);
	// Characters face +Y: look at them from the front.
	SetViewRotation(FRotator(-5.f, -90.f, 0.f));
	SetViewLocation(Target + FVector(0.f, Distance, Distance * 0.08f));
	SetLookAtLocation(Target);
	Invalidate();
}

void SVRoidPreviewViewport::Construct(const FArguments& InArgs)
{
	PreviewScene = MakeShareable(new FAdvancedPreviewScene(FPreviewScene::ConstructionValues()));
	PreviewScene->SetFloorVisibility(true);

	SEditorViewport::Construct(SEditorViewport::FArguments());

	PreviewComponent = NewObject<USkeletalMeshComponent>(GetTransientPackage(), NAME_None, RF_Transient);
	PreviewScene->AddComponent(PreviewComponent, FTransform::Identity);
}

SVRoidPreviewViewport::~SVRoidPreviewViewport()
{
	if (ViewportClient.IsValid())
	{
		ViewportClient->Viewport = nullptr;
	}
}

TSharedRef<FEditorViewportClient> SVRoidPreviewViewport::MakeEditorViewportClient()
{
	ViewportClient = MakeShareable(new FVRoidPreviewViewportClient(PreviewScene.Get(), SharedThis(this)));
	return ViewportClient.ToSharedRef();
}

void SVRoidPreviewViewport::SetPreviewMesh(USkeletalMesh* Mesh)
{
	if (!PreviewComponent)
	{
		return;
	}
	PreviewComponent->SetSkeletalMesh(Mesh);
	PreviewComponent->UpdateBounds();
	PreviewComponent->MarkRenderStateDirty();
	if (Mesh && ViewportClient.IsValid())
	{
		ViewportClient->FocusOn(Mesh->GetBounds());
	}
}
