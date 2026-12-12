#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "BBAvatarComponent.generated.h"

class UPoseableMeshComponent;

/** What the avatar needs each frame (world space). Same data on every machine (from the replicated pose). */
USTRUCT(BlueprintType)
struct FBBAvatarInput
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite) FTransform Head;        // HMD (eyes)
	UPROPERTY(BlueprintReadWrite) FTransform LeftHand;    // controller grip pose: location = where the hand is (after collision)
	UPROPERTY(BlueprintReadWrite) FTransform RightHand;
	UPROPERTY(BlueprintReadWrite) float LeftGrip = 0.f;   // 0..1
	UPROPERTY(BlueprintReadWrite) float LeftTrigger = 0.f;
	UPROPERTY(BlueprintReadWrite) float RightGrip = 0.f;
	UPROPERTY(BlueprintReadWrite) float RightTrigger = 0.f;
};

/**
 * Poses the player's body from the headset and the two hands:
 *  - body hangs under the head (Gorilla Tag style: no legs simulation), turning with the head's yaw;
 *  - head bone follows the HMD pitch/roll;
 *  - each arm is a two-bone IK chain from the shoulder to the real (collision-stopped) hand, elbow bending down/out;
 *  - hand orientation follows the controller; fingers curl with grip (middle finger + thumb) and trigger (index).
 * Writes into a poseable mesh (the full body). Any other mesh using the same skeleton (the first-person arms)
 * follows it via leader pose.
 */
UCLASS(ClassGroup = (Bloodbath), meta = (BlueprintSpawnableComponent))
class BLOODBATH_API UBBAvatarComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UBBAvatarComponent();

	UFUNCTION(BlueprintCallable, Category = "Bloodbath|Avatar")
	void Setup(UPoseableMeshComponent* InBody);

	UFUNCTION(BlueprintCallable, Category = "Bloodbath|Avatar")
	void ApplyPose(const FBBAvatarInput& In);

	/** Eye position relative to the body, facing +X (whatever way the mesh itself faces). The body is placed so this lands on the HMD. */
	float GetBodyYaw() const { return BodyYaw; }
	UPROPERTY(EditAnywhere, Category = "Avatar") FVector EyeInMesh = FVector(9.f, 0.f, 128.f);
	/** Largest curl per finger joint (deg) at full grip/trigger. */
	UPROPERTY(EditAnywhere, Category = "Avatar") float MaxCurlDeg = 70.f;
	/** Fraction of grip used to curl the thumb. */
	UPROPERTY(EditAnywhere, Category = "Avatar") float ThumbCurl = 0.55f;
	/** How fast the body turns to follow the head (1/s). */
	UPROPERTY(EditAnywhere, Category = "Avatar") float BodyTurnRate = 6.f;

	/** Sets the watch-hand bones (watch_hour_l / watch_min_l / watch_sec_l) of a watch cosmetic to the real local
	 * time. The hands turn about the dial's outward axis (from the forearm's line out to the hand bone). Call after
	 * the mesh's pose is set; does nothing if the mesh has no watch bones. */
	static void ApplyWatchTime(UPoseableMeshComponent* Mesh);

	/** For tests: world position of a bone after the last ApplyPose. */
	UFUNCTION(BlueprintPure, Category = "Bloodbath|Avatar")
	FVector GetBoneWorld(FName Bone) const;

private:
	struct FArm
	{
		int32 Upper = INDEX_NONE, Lower = INDEX_NONE, Hand = INDEX_NONE, Grip = INDEX_NONE;
		float UpperLen = 0.f, LowerLen = 0.f;
		FQuat HandRestBasis = FQuat::Identity; // rest-pose hand frame: X = along the hand, Z = out of the palm
		FVector GripInHand = FVector::ZeroVector; // grip point relative to the wrist, in that frame
	};
	struct FFingerBone { int32 Bone = INDEX_NONE; FVector AxisLocal = FVector::XAxisVector; int32 Kind = 0; bool bLeft = true; };

	void CacheSkeleton();
	void SolveArm(const FArm& Arm, const FTransform& HandTarget, bool bLeft, const FTransform& CompXf);
	void AimBoneCS(int32 Bone, int32 Child, const FVector& TargetCS, const FVector& Pole);
	FQuat BoneCS(int32 Bone) const;
	FVector BoneLocCS(int32 Bone) const;
	void SetBoneCSRotation(int32 Bone, const FQuat& CSRot);

	TWeakObjectPtr<UPoseableMeshComponent> Body;
	TArray<FTransform> RefLocal;      // ref pose, local
	TArray<FTransform> RefCS;         // ref pose, component space
	TArray<int32> Parent;
	TArray<FTransform> PoseCS;        // working pose, component space (rebuilt from Local)
	int32 Pelvis = INDEX_NONE, Spine = INDEX_NONE, HeadBone = INDEX_NONE;
	FArm Arms[2];
	TArray<FFingerBone> Fingers;
	FQuat MeshFix = FQuat::Identity;   // turns the mesh's own forward onto +X
	FVector MeshFwd = FVector::XAxisVector; // mesh forward in its component space
	float BodyYaw = 0.f;
	bool bHaveYaw = false;
	bool bCached = false;

	void RebuildCS();
};
