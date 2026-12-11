#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "BBInjuryTypes.h"
#include "BBHitboxComponent.generated.h"

class USkinnedMeshComponent;
class UCapsuleComponent;

/** One body part's hit capsule: a segment between two points on the skeleton, plus a radius. */
USTRUCT(BlueprintType)
struct FBBHitboxShape
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly) EBBBodyPart Part = EBBBodyPart::Torso;
	/** Segment start bone. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName BoneA;
	/** Segment end bone. None = BoneA + EndOffset (in BoneA's component-space rest frame, cm). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName BoneB;
	/** Second end bone averaged with BoneB (e.g. both finger roots for the hand). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName BoneB2;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FVector EndOffset = FVector::ZeroVector;
	/** Extends the segment past BoneB by this fraction (hands/fingers). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float Extend = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float Radius = 8.f;
};

/** Where every hit capsule was at one moment (world space), for lag-compensated hit checks. */
struct FBBHitboxSnapshot
{
	double Time = 0.0;
	TArray<FVector, TInlineAllocator<10>> A;
	TArray<FVector, TInlineAllocator<10>> B;
};

/** Result of a hitbox query. */
USTRUCT(BlueprintType)
struct FBBHitboxHit
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly) bool bHit = false;
	UPROPERTY(BlueprintReadOnly) EBBBodyPart Part = EBBBodyPart::Torso;
	/** Point on the capsule surface closest to the query segment. */
	UPROPERTY(BlueprintReadOnly) FVector Point = FVector::ZeroVector;
	/** 0..1 along the query segment (earliest hit wins). */
	UPROPERTY(BlueprintReadOnly) float Along = 1.f;
	/** 0..1 along the hit part's own bone segment (0 = its root joint, e.g. the shoulder for the upper arm). */
	UPROPERTY(BlueprintReadOnly) float AlongBone = 0.f;
};

/**
 * Per-body-part hitboxes that follow the posed body. Each part (head, torso, upper arm, forearm, hand, legs) gets a
 * capsule that:
 *  - exists as a real UCapsuleComponent (object type Pawn): weapons/thrown things overlap it, other players' hands
 *    can climb on it, severed limbs bounce off it;
 *  - is recorded every tick on the server (about 1 s of history), so the server can check a hit against where the
 *    target WAS when the attacker swung (lag compensation: rewind targets only, never the attacker).
 * Damage still goes through UBBInjuryComponent on the server; this only answers "which part, where".
 */
UCLASS(ClassGroup = (Bloodbath), meta = (BlueprintSpawnableComponent))
class BLOODBATH_API UBBHitboxComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UBBHitboxComponent();

	/** The posed mesh the capsules follow (bone names as in SK_Player). */
	UFUNCTION(BlueprintCallable, Category = "Bloodbath|Hitbox")
	void Setup(USkinnedMeshComponent* InMesh);

	/** Moves the capsules to the current pose and records a snapshot (server). Called by the pawn after posing. */
	void UpdateFromPose();

	/** Hit check of a swept sphere (Start->End, Radius) against the capsules as they were at Time (server time).
	 *  Time <= 0 = now. Time older than the history = the oldest snapshot. */
	UFUNCTION(BlueprintCallable, Category = "Bloodbath|Hitbox")
	FBBHitboxHit TraceAtTime(FVector Start, FVector End, float Radius, double Time = 0.0) const;

	/** Which part a capsule component belongs to (for overlap/physics hits). False if it's not one of ours. */
	UFUNCTION(BlueprintPure, Category = "Bloodbath|Hitbox")
	bool GetPartForComponent(const UPrimitiveComponent* Component, EBBBodyPart& OutPart) const;

	UFUNCTION(BlueprintPure, Category = "Bloodbath|Hitbox")
	UCapsuleComponent* GetCapsule(EBBBodyPart Part) const;

	/** Turns a part's capsule off (severed limbs no longer get hit on the body). */
	UFUNCTION(BlueprintCallable, Category = "Bloodbath|Hitbox")
	void SetPartEnabled(EBBBodyPart Part, bool bEnabled);

	/** Draw the capsules (also: console "bb.ShowHitboxes 1"). */
	UPROPERTY(EditAnywhere, Category = "Hitbox") bool bDebugDraw = false;
	/** Seconds of history kept for lag compensation. */
	UPROPERTY(EditAnywhere, Category = "Hitbox") float HistorySeconds = 1.0f;
	/** The capsules. Defaults fit SK_Player; edit when the real model drops in. */
	UPROPERTY(EditAnywhere, Category = "Hitbox") TArray<FBBHitboxShape> Shapes;

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	/** Current world-space segment of a shape (after UpdateFromPose). */
	bool GetSegment(int32 ShapeIndex, FVector& OutA, FVector& OutB) const;

private:
	bool ComputeSegment(const FBBHitboxShape& S, FVector& OutA, FVector& OutB) const;

	TWeakObjectPtr<USkinnedMeshComponent> Mesh;
	UPROPERTY(Transient) TArray<TObjectPtr<UCapsuleComponent>> Capsules;
	TArray<bool> Enabled;
	TArray<FVector> CurA, CurB;
	TArray<FBBHitboxSnapshot> History; // ring buffer
	int32 HistoryHead = 0;
	int32 HistoryCount = 0;
};
