#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/GameModeBase.h"
#include "BBInjuryTypes.h"
#include "BBGoreTest.generated.h"

class UStaticMeshComponent;
class UCameraComponent;
class ABBPuppet;

/**
 * Gore test blade: a flat, sword-sized rectangle with a handle. Moved by hand (the test pawn drags it with the mouse);
 * as it moves, points along the blade are swept against every puppet's hitboxes and hits go through the real injury
 * rules:  moving edge-first = Sharp (cuts, can sever), tip-first = Pierce (stab), flat side = Blunt (slap/bruise).
 * Impact speed = how fast the blade point moved, so a slow touch does nothing and a fast swing cuts.
 */
UCLASS()
class BLOODBATH_API ABBGoreTestBlade : public AActor
{
	GENERATED_BODY()

public:
	ABBGoreTestBlade();
	virtual void Tick(float DeltaSeconds) override;

	/** Blade size (cm): width (edge to edge), thickness, length. Handle hangs below the blade. */
	UPROPERTY(EditAnywhere, Category = "Blade") FVector BladeSize = FVector(7.f, 1.2f, 95.f);
	/** Below this point speed (cm/s) nothing happens. Above, damage grows with speed (injury rules). */
	UPROPERTY(EditAnywhere, Category = "Blade") float MinHitSpeed = 250.f;
	/** Fast mouse flicks can be absurd: clamp the speed used for damage. */
	UPROPERTY(EditAnywhere, Category = "Blade") float MaxHitSpeed = 1800.f;
	/** A mouse drag is far slower than a real arm swing (a hard VR swing is 800-1800 cm/s at the tip; dragging gives
	 *  300-700): scale the dragged speed up so a good mouse swing hits like a good real one. */
	UPROPERTY(EditAnywhere, Category = "Blade") float SwingSpeedScale = 2.5f;
	/** Moves faster than this (cm/s) are the blade being reset or jumping, not swinging: no hit. */
	UPROPERTY(EditAnywhere, Category = "Blade") float TeleportSpeed = 6000.f;
	/** Seconds before the same body part can be hit again by this blade. */
	UPROPERTY(EditAnywhere, Category = "Blade") float PartCooldown = 0.25f;

	/** VR: the blade can be gripped (grip squeeze near the handle), follows the hand, drops when let go and returns
	 *  to where it started a few seconds later. Used by the VR gore test and the playtest kit. */
	void SetVRMode(bool bOn) { bVRMode = bOn; if (bOn) { SwingSpeedScale = 1.f; HomeLoc = GetActorLocation(); HomeRot = GetActorRotation(); } }
	bool IsHeld() const { return HeldBy != -1; }
	UPROPERTY(EditAnywhere, Category = "Blade") float GrabRadius = 40.f;
	UPROPERTY(EditAnywhere, Category = "Blade") float ReturnAfter = 4.f;

	/** Last hit, for the on-screen readout. */
	FString LastHitText;

protected:
	virtual void BeginPlay() override;

	UPROPERTY(VisibleAnywhere) TObjectPtr<USceneComponent> Grip;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Blade;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Guard;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Handle;

private:
	bool bVRMode = false;
	int32 HeldBy = -1;        // -1 nobody, 0 left hand, 1 right hand
	float LooseTime = 0.f;
	FVector HomeLoc = FVector::ZeroVector;
	FRotator HomeRot = FRotator::ZeroRotator;
	void UpdateVRGrab(float Dt);
	static constexpr int32 NumSamples = 6;
	FVector PrevSamples[NumSamples];
	bool bHavePrev = false;
	TMap<TPair<TWeakObjectPtr<ABBPuppet>, uint8>, double> LastHitTime;
	void SamplePoints(FVector Out[NumSamples]) const;
};

/**
 * Desktop pawn for the gore test (no headset). Mouse cursor visible.
 *  Left mouse on the blade: grab and drag it (it follows the cursor at the depth you grabbed it).
 *  Mouse wheel: tilt the blade.  Shift + wheel: push it away / pull it closer.  Q / E: roll it.  Right mouse + move: look around.  W/A/S/D: move.
 *  R: new dummy.  T: reset the blade.  H: show/hide hitboxes.
 */
UCLASS()
class BLOODBATH_API ABBGoreTestPawn : public APawn
{
	GENERATED_BODY()

public:
	ABBGoreTestPawn();
	virtual void Tick(float DeltaSeconds) override;

protected:
	virtual void BeginPlay() override;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UCameraComponent> Camera;

private:
	TWeakObjectPtr<AActor> Held;
	float GrabDepth = 0.f;
	FVector GrabOffset = FVector::ZeroVector;   // blade origin minus the grabbed point
	float Yaw = 0.f, Pitch = -12.f;
	bool bShowHitboxes = false;
};

/** Game mode for L_GoreTest: the test pawn, one dummy player standing in front, and the blade. */
UCLASS()
class BLOODBATH_API ABBGoreTestGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	ABBGoreTestGameMode();
	virtual void StartPlay() override;
	virtual UClass* GetDefaultPawnClassForController_Implementation(AController* InController) override;

	/** Removes the dummy (and its cut-off pieces and blood) and stands a fresh one up. */
	UFUNCTION(BlueprintCallable, Category = "Bloodbath|GoreTest") void ResetDummy();
	UFUNCTION(BlueprintCallable, Category = "Bloodbath|GoreTest") void ResetBlade();

	ABBPuppet* GetDummy() const { return Dummy.Get(); }
	ABBGoreTestBlade* GetBlade() const { return Blade.Get(); }

	UPROPERTY(EditAnywhere, Category = "GoreTest") FVector DummyLocation = FVector(220.f, 0.f, 0.f);
	/** Starts beside the dummy at its depth, so dragging it sideways/down goes through the body. */
	UPROPERTY(EditAnywhere, Category = "GoreTest") FVector BladeLocation = FVector(212.f, 105.f, 70.f);
	/** With a headset: the blade waits at hand height in front of the player instead. */
	UPROPERTY(EditAnywhere, Category = "GoreTest") FVector VRBladeLocation = FVector(70.f, 45.f, 100.f);

private:
	TWeakObjectPtr<ABBPuppet> Dummy;
	TWeakObjectPtr<ABBGoreTestBlade> Blade;
};
