#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "BBHandLocomotionComponent.generated.h"

class USceneComponent;
class UBBInjuryComponent;

/** Runtime state of one hand for arm locomotion. */
USTRUCT(BlueprintType)
struct FBBLocoHand
{
	GENERATED_BODY()

	/** Where the hand actually is (stops at surfaces), world space. Drive the visible hand from this. */
	UPROPERTY(BlueprintReadOnly) FVector Position = FVector::ZeroVector;
	UPROPERTY(BlueprintReadOnly) bool bTouching = false;
	UPROPERTY(BlueprintReadOnly) FVector SurfaceNormal = FVector::UpVector;
	UPROPERTY(BlueprintReadOnly) TWeakObjectPtr<UPrimitiveComponent> Surface;
	/** 0..1 from the injury system. 0 = hand can't touch or push. */
	UPROPERTY(BlueprintReadOnly) float Strength = 1.f;
	bool bInitialised = false;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FBBHandContact, bool, bLeft, FVector, Location, float, Speed);

/**
 * Gorilla-Tag-style locomotion: the player has no stick walking. Hands stop at surfaces;
 * pulling or pushing a hand that is stopped on a surface moves the body the opposite way.
 * Letting go keeps the momentum, so a hard push down is a jump.
 *
 * Moves the owner actor (the VR origin). The HMD camera and the motion controllers are children of it,
 * so the headset always drives the view — nothing here overrides head tracking.
 * Runs on the locally controlled machine; the pawn sends the result to the server for validation.
 */
UCLASS(ClassGroup = (Bloodbath), meta = (BlueprintSpawnableComponent))
class BLOODBATH_API UBBHandLocomotionComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UBBHandLocomotionComponent();

	/** Head = HMD camera, hands = motion controller components (raw tracking). */
	UFUNCTION(BlueprintCallable, Category = "Bloodbath|Locomotion")
	void Setup(USceneComponent* InHead, USceneComponent* InLeftController, USceneComponent* InRightController, UBBInjuryComponent* InInjury);

	UFUNCTION(BlueprintPure, Category = "Bloodbath|Locomotion")
	const FBBLocoHand& GetHand(bool bLeft) const { return bLeft ? Left : Right; }

	UFUNCTION(BlueprintPure, Category = "Bloodbath|Locomotion")
	FVector GetVelocity() const { return Velocity; }

	UFUNCTION(BlueprintPure, Category = "Bloodbath|Locomotion")
	bool IsGrounded() const { return bBodyGrounded || Left.bTouching || Right.bTouching; }

	/** Teleport-safe reset (spawn, respawn, server correction). */
	/** Thumbstick walking: desired horizontal velocity (cm/s, world space), added to the arm locomotion. */
	void SetStickVelocity(const FVector& V) { StickVelocity = V; }

	UFUNCTION(BlueprintCallable, Category = "Bloodbath|Locomotion")
	void ResetState();

	/** External push (knockback, explosions). */
	UFUNCTION(BlueprintCallable, Category = "Bloodbath|Locomotion")
	void AddImpulse(FVector Impulse) { Velocity += Impulse; }

	/** Fires when a hand newly touches a surface: for hand impact sounds and haptics. */
	UPROPERTY(BlueprintAssignable) FBBHandContact OnHandContact;

	// ---- Tuning (cm, cm/s) ----
	UPROPERTY(EditAnywhere, Category = "Tuning") float HandRadius = 5.f;
	UPROPERTY(EditAnywhere, Category = "Tuning") float BodyRadius = 18.f;
	/** Body capsule height from just above the eyes down to where the stub legs touch the floor.
	 *  This fixes the in-game eye height (~BodyHeight - BodyRadius) whatever the player's real height. */
	UPROPERTY(EditAnywhere, Category = "Tuning") float BodyHeight = 125.f;
	/** The body collider stops this far below the eyes, so the head passes through things (reach over a table, lean into the sword). */
	UPROPERTY(EditAnywhere, Category = "Tuning") float HeadClearance = 45.f;
	UPROPERTY(EditAnywhere, Category = "Tuning") float Gravity = 980.f;
	/** Multiplies the release velocity (Gorilla Tag's "jump multiplier"). */
	UPROPERTY(EditAnywhere, Category = "Tuning") float LaunchMultiplier = 1.1f;
	UPROPERTY(EditAnywhere, Category = "Tuning") float MaxLaunchSpeed = 650.f;
	UPROPERTY(EditAnywhere, Category = "Tuning") float MaxFallSpeed = 2500.f;
	/** Air drag per second (fraction of horizontal velocity lost). */
	UPROPERTY(EditAnywhere, Category = "Tuning") float AirDrag = 0.15f;
	/** Ground friction per second when the body rests on the floor with no hand contact. */
	UPROPERTY(EditAnywhere, Category = "Tuning") float GroundFriction = 6.f;
	/** Pulling a hand this far from where it's stuck releases it (prevents rubber-banding). */
	UPROPERTY(EditAnywhere, Category = "Tuning") float MaxArmStretch = 25.f;
	/** Ignore hand moves under this distance per frame (tracking jitter). */
	UPROPERTY(EditAnywhere, Category = "Tuning") float JitterThreshold = 0.05f;
	/** Steepest surface (deg) that counts as floor for the body. */
	UPROPERTY(EditAnywhere, Category = "Tuning") float MaxFloorAngle = 50.f;

	/** Scales every distance/speed tuning (the player is S times bigger than life). */
	void ScaleTuning(float S);

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

protected:
	virtual void BeginPlay() override;

private:
	void UpdateHandStrength();
	/** Sweeps a hand from its last position toward the tracked controller. Returns the push (body offset) it wants. */
	FVector StepHand(FBBLocoHand& Hand, const FVector& Target, bool bLeft, float DeltaTime);
	/** Moves the owner by Delta with the body sphere, sliding along walls. Returns the movement applied. */
	FVector MoveBody(const FVector& Delta);
	FVector BodyCentre() const;
	/** Feet-to-top extents of the body collider: the feet are the tracked floor (the actor's origin). */
	void BodyExtents(float& OutBottom, float& OutTop) const;

	TWeakObjectPtr<USceneComponent> Head;
	TWeakObjectPtr<USceneComponent> LeftController;
	TWeakObjectPtr<USceneComponent> RightController;
	TWeakObjectPtr<UBBInjuryComponent> Injury;

	FBBLocoHand Left;
	FBBLocoHand Right;
	FVector Velocity = FVector::ZeroVector;
	FVector StickVelocity = FVector::ZeroVector;
	bool bBodyGrounded = false;
	bool bWasTouching = false;

	/** Recent per-frame body velocities while hands touch, averaged on release. */
	static constexpr int32 HistorySize = 6;
	FVector History[HistorySize];
	int32 HistoryIndex = 0;
	int32 HistoryCount = 0;
};
