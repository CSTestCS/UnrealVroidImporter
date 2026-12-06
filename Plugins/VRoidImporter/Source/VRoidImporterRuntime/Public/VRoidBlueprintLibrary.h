#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "VRoidBlueprintLibrary.generated.h"

class USkeletalMesh;
class USkeletalMeshComponent;
class UVRoidModelData;
class UAnimSequence;

UCLASS()
class VROIDIMPORTERRUNTIME_API UVRoidBlueprintLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/** Returns the VRoid data (spring bones, colliders, expressions, humanoid map) stored on a mesh imported by the VRoid importer. */
	UFUNCTION(BlueprintPure, Category = "VRoid")
	static UVRoidModelData* GetVRoidModelData(USkeletalMesh* Mesh);

	/** Names of the VRM expressions (blend shape groups) of the mesh on this component. */
	UFUNCTION(BlueprintPure, Category = "VRoid")
	static TArray<FName> GetVRoidExpressionNames(USkeletalMeshComponent* Component);

	/**
	 * Drives a VRM expression (e.g. "Joy", "happy", "A", "aa", "Blink") by setting the morph targets bound to it.
	 * Matches either the expression name or its preset name (case-insensitive). Returns false if not found.
	 */
	UFUNCTION(BlueprintCallable, Category = "VRoid")
	static bool SetVRoidExpression(USkeletalMeshComponent* Component, FName Expression, float Weight);

	/** Sets every morph target bound to any expression back to 0. */
	UFUNCTION(BlueprintCallable, Category = "VRoid")
	static void ResetVRoidExpressions(USkeletalMeshComponent* Component);

	/**
	 * Makes split VRoid parts (e.g. the "_Armor" mesh) follow the body: they copy the body's final
	 * pose (animation + spring bones) through master pose.
	 */
	UFUNCTION(BlueprintCallable, Category = "VRoid")
	static void AttachVRoidPartsToBody(USkeletalMeshComponent* Body, const TArray<USkeletalMeshComponent*>& Parts);

	/**
	 * Sets up a VRoid model to be animated by a base component (a component playing SK_VRoid_Base with an
	 * Anim Blueprint made for the base skeleton, typically the Character's Mesh).
	 * Attaches Model to BaseComponent, keeps the base animating even when it is hidden, and optionally hides it.
	 * The model's own post-process Anim Blueprint (created by the importer) then inherits the base's rotations.
	 */
	UFUNCTION(BlueprintCallable, Category = "VRoid")
	static void SetupVRoidModelOnBase(USkeletalMeshComponent* Model, USkeletalMeshComponent* BaseComponent, bool bHideBase = true);

	/**
	 * Plays an animation of the BASE skeleton directly on a VRoid model (no base component needed).
	 * Works through the "VRoid Retarget From Base" node of the model's post-process / main Anim Blueprint.
	 * Returns false if no such node was found.
	 */
	UFUNCTION(BlueprintCallable, Category = "VRoid")
	static bool SetVRoidBaseAnimation(USkeletalMeshComponent* Model, UAnimSequence* BaseAnimation, bool bLoop = true, float PlayRate = 1.f);
};
