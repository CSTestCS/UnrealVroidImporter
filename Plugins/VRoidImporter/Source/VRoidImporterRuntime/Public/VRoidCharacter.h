// VRoid Importer - ready-to-play character for imported VRoid models.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "VRoidCharacter.generated.h"

class USkeletalMeshComponent;

/**
 * Character for imported VRoid models. The importer creates a Blueprint of it for every model (BP_<Model>).
 *
 *  - Mesh (inherited)   : SK_VRoid_Base playing an Anim Blueprint made for the base skeleton. Hidden, but it keeps
 *                         animating: it is the animation driver.
 *  - VRoidModel         : the imported model with its own skeleton. Its post-process Anim Blueprint inherits the
 *                         base's bone rotations (no stretching) and simulates the spring bones.
 *  - children of VRoidModel that use split parts of the same model follow it through master pose.
 */
UCLASS(Blueprintable)
class VROIDIMPORTERRUNTIME_API AVRoidCharacter : public ACharacter
{
	GENERATED_BODY()

public:
	AVRoidCharacter(const FObjectInitializer& ObjectInitializer);

	/** The visible VRoid model, attached to the (hidden) base mesh. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VRoid")
	USkeletalMeshComponent* VRoidModel = nullptr;

	/** Hide the base mesh (it keeps animating). Turn off to compare the base and the model side by side. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VRoid")
	bool bHideBaseMesh = true;

	/** Re-applies the setup: base visibility / ticking, tick order, and master pose of split parts. */
	UFUNCTION(BlueprintCallable, Category = "VRoid")
	void RefreshVRoidSetup();

	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void PostInitializeComponents() override;
};
