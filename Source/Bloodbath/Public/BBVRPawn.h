#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Pawn.h"
#include "Engine/NetSerialization.h"
#include "BBInjuryTypes.h"
#include "BBVRPawn.generated.h"

class UCameraComponent;
class UMotionControllerComponent;
class USphereComponent;
class UBBHandLocomotionComponent;
class UBBInjuryComponent;
class UMaterialParameterCollection;
class UPoseableMeshComponent;
class USkeletalMeshComponent;
class UAnimInstance;
class USkeletalMesh;
class UBBAvatarComponent;
class UBBHitboxComponent;
class UBBGoreComponent;

/** Compact VR pose sent by the owning client and replicated to everyone else. World space. */
USTRUCT()
struct FBBVRPose
{
	GENERATED_BODY()

	UPROPERTY() FVector_NetQuantize10 Origin;
	UPROPERTY() FVector_NetQuantize10 Head;
	UPROPERTY() FRotator HeadRot = FRotator::ZeroRotator;
	UPROPERTY() FVector_NetQuantize10 LeftHand;
	UPROPERTY() FRotator LeftRot = FRotator::ZeroRotator;
	UPROPERTY() FVector_NetQuantize10 RightHand;
	UPROPERTY() FRotator RightRot = FRotator::ZeroRotator;
	/** Finger curl 0..255: grip and trigger per hand (drives the visible fingers on every machine). */
	UPROPERTY() uint8 LeftGrip = 0;
	UPROPERTY() uint8 LeftTrigger = 0;
	UPROPERTY() uint8 RightGrip = 0;
	UPROPERTY() uint8 RightTrigger = 0;
};

/**
 * BLOODBATH VR player. Built for VR first: the root is the tracking origin, the camera is locked
 * to the headset, and the hands are the motion controllers. Movement is arm-powered
 * (UBBHandLocomotionComponent), predicted on the owning client and checked by the server.
 * Damage is server-only (UBBInjuryComponent).
 */
UCLASS()
class BLOODBATH_API ABBVRPawn : public APawn
{
	GENERATED_BODY()

public:
	ABBVRPawn();

	virtual void Tick(float DeltaSeconds) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UFUNCTION(BlueprintPure, Category = "Bloodbath") UBBInjuryComponent* GetInjury() const { return Injury; }
	UFUNCTION(BlueprintPure, Category = "Bloodbath") UBBHandLocomotionComponent* GetLocomotion() const { return Locomotion; }
	/** Hand collider (the hand's real position after collision) — use for grabbing and hit tests. */
	/** Grip squeeze 0..1 of a hand (as shown on the avatar). */
	UFUNCTION(BlueprintPure, Category = "Bloodbath") float GetGrip(bool bLeft) const { return (bLeft ? ShownPose.LeftGrip : ShownPose.RightGrip) / 255.f; }
	UFUNCTION(BlueprintPure, Category = "Bloodbath") USphereComponent* GetHandCollider(bool bLeft) const { return bLeft ? LeftHand : RightHand; }
	UFUNCTION(BlueprintPure, Category = "Bloodbath") UBBHitboxComponent* GetHitboxes() const { return Hitboxes; }
	UFUNCTION(BlueprintPure, Category = "Bloodbath") UBBGoreComponent* GetGore() const { return Gore; }
	UFUNCTION(BlueprintPure, Category = "Bloodbath") UBBAvatarComponent* GetAvatar() const { return Avatar; }
	/** Full body: seen by everyone except its owner. */
	UFUNCTION(BlueprintPure, Category = "Bloodbath") UPoseableMeshComponent* GetBody() const { return Body; }
	/** Arms only: seen only by the owner (your own body is invisible to you, your arms are not). */
	UFUNCTION(BlueprintPure, Category = "Bloodbath") UPoseableMeshComponent* GetFirstPersonArms() const { return FirstPersonArms; }

	/** Server: hit check against this player's body as it was at Time (lag compensation). */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Bloodbath")
	bool ServerCheckHit(FVector Start, FVector End, float Radius, double Time, EBBBodyPart& OutPart, FVector& OutPoint) const;

	/** Desktop testing without a headset: mouse look, hands held in front, W = arm-run, Space = arm-jump. */
	UPROPERTY(EditAnywhere, Category = "Desktop") bool bAllowDesktopMode = true;
	UPROPERTY(EditAnywhere, Category = "Desktop") float DesktopEyeHeight = 112.f;

	/** Server: move the player (spawn, respawn). */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Bloodbath")
	void ServerTeleport(FVector NewOrigin);

	/** Max speed (cm/s) the server accepts from a client before correcting it. */
	UPROPERTY(EditAnywhere, Category = "Network") float MaxAcceptedSpeed = 3000.f;
	/** Max distance (cm) a hand may be from the head before the server clamps it. */
	UPROPERTY(EditAnywhere, Category = "Network") float MaxArmReach = 110.f;
	/** Pose sends per second from the owning client. */
	UPROPERTY(EditAnywhere, Category = "Network") float PoseSendRate = 30.f;

	/** Collection the grass material reads: up to 8 nearby hands/bodies (xyz + radius) bend the grass. */
	UPROPERTY(EditAnywhere, Category = "Grass") TSoftObjectPtr<UMaterialParameterCollection> GrassTouchCollection;

	/** Player meshes (swap for the real model: same bone names). */
	UPROPERTY(EditAnywhere, Category = "Body") TSoftObjectPtr<USkeletalMesh> BodyMesh;
	UPROPERTY(EditAnywhere, Category = "Body") TSoftObjectPtr<USkeletalMesh> ArmsMesh;

	/** Cosmetic: the two-tone dive watch on the left wrist (same skeleton; copies the body's pose, real-time hands).
	 * Off = not worn. (Picked in the lobby later.) */
	UPROPERTY(EditAnywhere, Category = "Cosmetics") bool bWearWatch = true;
	UPROPERTY(EditAnywhere, Category = "Cosmetics") TSoftObjectPtr<USkeletalMesh> WatchMesh;

protected:
	virtual void BeginPlay() override;

	UPROPERTY(VisibleAnywhere) TObjectPtr<USceneComponent> VROrigin;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UCameraComponent> Camera;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UMotionControllerComponent> LeftController;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UMotionControllerComponent> RightController;
	/** Head hitbox/visual anchor, follows the (replicated) head pose on every machine. */
	UPROPERTY(VisibleAnywhere) TObjectPtr<USceneComponent> HeadAnchor;
	UPROPERTY(VisibleAnywhere) TObjectPtr<USphereComponent> LeftHand;
	UPROPERTY(VisibleAnywhere) TObjectPtr<USphereComponent> RightHand;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UBBHandLocomotionComponent> Locomotion;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UBBInjuryComponent> Injury;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UPoseableMeshComponent> Body;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UPoseableMeshComponent> FirstPersonArms;
	/** The engine's stock VR hands (XRMannequins), shown to the owner on the controllers. */
	UPROPERTY(VisibleAnywhere) TObjectPtr<USkeletalMeshComponent> DefaultHandL;
	UPROPERTY(VisibleAnywhere) TObjectPtr<USkeletalMeshComponent> DefaultHandR;
	/** The player's own modelled arms: off (the stock VR hands are shown instead). The dummy/other bodies keep theirs. */
	UPROPERTY(EditAnywhere, Category = "Body") float ChestBack = 14.f;   // cm: your own torso is drawn this far behind where it really is, so the chest does not sit under your eyes
	UPROPERTY(EditAnywhere, Category = "Body") float ChestDown = 4.f;    // cm lower
	UPROPERTY(EditAnywhere, Category = "Body") bool bShowFirstPersonArms = true;   // the player model's own arms and hands (the stock VR hands are not used)
	/** How much bigger than life the player is (world-to-meters scale; the body, hands and collision scale with it). */
	UPROPERTY(EditAnywhere, Category = "Body") float PlayerScale = 1.25f;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UBBGoreComponent> Gore;
	/** Left thumbstick walks, right thumbstick turns (on top of the arm locomotion). */
	UPROPERTY(EditAnywhere, Category = "Locomotion") bool bStickLocomotion = true;
	UPROPERTY(EditAnywhere, Category = "Locomotion") float StickSpeed = 230.f;
	UPROPERTY(EditAnywhere, Category = "Locomotion") float StickTurnSpeed = 110.f;
	/** Hand-mesh offset from the tracked hand (tuned for the XRMannequins hands). */
	UPROPERTY(EditAnywhere, Category = "Body") FRotator DefaultHandRotation = FRotator(0.f, 0.f, 0.f);
	UPROPERTY(EditAnywhere, Category = "Body") FVector DefaultHandOffset = FVector::ZeroVector;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UPoseableMeshComponent> Watch;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UBBAvatarComponent> Avatar;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UBBHitboxComponent> Hitboxes;

	/** Latest accepted pose, replicated to everyone except the owner. */
	UPROPERTY(ReplicatedUsing = OnRep_Pose) FBBVRPose RepPose;
	UFUNCTION() void OnRep_Pose();

	UFUNCTION(Server, Unreliable) void ServerSendPose(const FBBVRPose& Pose);
	UFUNCTION(Client, Reliable) void ClientCorrect(FVector Origin);

private:
	FBBVRPose MakeLocalPose() const;
	void UpdateGrassTouch();
	UPROPERTY(Transient) TObjectPtr<UMaterialParameterCollection> LoadedGrassTouch;
	void ApplyPose(const FBBVRPose& Pose, bool bSnap, float DeltaSeconds);

	float PoseSendAccumulator = 0.f;
	double LastServerPoseTime = 0.0;
	bool bHasServerPose = false;
	FBBVRPose TargetPose; // remote proxies interpolate toward this
	FBBVRPose ShownPose;  // what the avatar shows (fingers) on this machine

	void ReadFingerInput(FBBVRPose& Pose) const;
	void CopyPoseToArms();
	void UpdateDefaultHands();
	void ApplyStickInput(float Dt);
	void ApplyPlayerScale();
	float TrackingOriginCheck = 0.f;
	TArray<int32> ArmsToBody; // arms bone index -> body bone index
	TArray<int32> WatchToBody; // watch bone index -> body bone index
	void CopyPoseToWatch();
	void UpdateAvatar();
	UFUNCTION() void HandlePartSevered(EBBBodyPart Part, FVector Direction);

	// Desktop (no headset) testing
	bool IsDesktopMode() const;
	void TickDesktop(float DeltaSeconds);
	float DesktopYaw = 0.f, DesktopPitch = 0.f, DesktopPhase = 0.f, DesktopJump = -1.f;
};
