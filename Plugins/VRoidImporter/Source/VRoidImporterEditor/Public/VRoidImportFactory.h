#pragma once

#include "CoreMinimal.h"
#include "Factories/Factory.h"
#include "VRoidImportFactory.generated.h"

/**
 * Imports .vrm files (VRM 0.x and 1.0).
 *
 * First import: establishes the base VRoid skeleton and mesh (SKEL_VRoid_Base / SK_VRoid_Base) and the base
 * parent materials. Every import (including the first) then:
 *  - gives the model its own skeleton; at runtime it inherits the base's bone rotations (no stretching),
 *  - lets the user pick a parent material per slot and split slots into group meshes (with preview),
 *  - creates textures and material instances suffixed with the model name,
 *  - converts VRM colliders into a Physics Asset and spring bones into runtime data,
 *  - creates a post-process Anim Blueprint and a ready-to-play character Blueprint.
 */
UCLASS(hidecategories = Object)
class VROIDIMPORTEREDITOR_API UVRoidImportFactory : public UFactory
{
	GENERATED_BODY()

public:
	UVRoidImportFactory(const FObjectInitializer& ObjectInitializer);

	virtual UObject* FactoryCreateFile(UClass* InClass, UObject* InParent, FName InName, EObjectFlags Flags,
		const FString& Filename, const TCHAR* Parms, FFeedbackContext* Warn, bool& bOutOperationCanceled) override;
	virtual bool FactoryCanImport(const FString& Filename) override;

private:
	UObject* ImportVRM(UObject* InParent, FName InName, EObjectFlags Flags, const FString& Filename, FFeedbackContext* Warn, bool& bOutOperationCanceled);
};
