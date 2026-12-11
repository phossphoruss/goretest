#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "BBInjuryTypes.h"
#include "BBPuppet.generated.h"

class UPoseableMeshComponent;
class UBBInjuryComponent;
class UBBGoreComponent;
class ABBSeveredLimb;
class UBBHitboxComponent;

/**
 * A posable player body with the real injury + gore components, for cinematics (trailers, district intros) and
 * automated gore tests. Bones are posed directly; damage goes through the normal injury rules.
 */
UCLASS()
class BLOODBATH_API ABBPuppet : public AActor
{
	GENERATED_BODY()

public:
	ABBPuppet();

	/** Rotates a bone away from its rest pose (rotation applied in the parent bone's frame). */
	UFUNCTION(BlueprintCallable, Category = "Bloodbath|Puppet")
	void SetBoneDelta(FName Bone, FRotator Delta);

	/** Points a bone (by its rest direction toward its child) at a world location. */
	UFUNCTION(BlueprintCallable, Category = "Bloodbath|Puppet")
	void AimBone(FName Bone, FVector WorldTarget);

	UFUNCTION(BlueprintCallable, Category = "Bloodbath|Puppet")
	void ResetPose();

	UFUNCTION(BlueprintPure, Category = "Bloodbath|Puppet")
	FVector GetBoneWorldLocation(FName Bone) const;

	/** A hit through the injury system (server rules apply). */
	UFUNCTION(BlueprintCallable, Category = "Bloodbath|Puppet")
	bool Hit(EBBBodyPart Part, EBBDamageKind Kind, float ImpactSpeed, float Severity, FVector Point, FVector Direction, float AlongBone = -1.f);

	/** Grabs a limb and rips it off along PullDirection. Returns the torn-off limb (nullptr if nothing came off). */
	UFUNCTION(BlueprintCallable, Category = "Bloodbath|Puppet")
	ABBSeveredLimb* RipOff(EBBBodyPart Part, FVector PullDirection);

	UFUNCTION(BlueprintPure, Category = "Bloodbath|Puppet") UPoseableMeshComponent* GetBody() const { return Body; }
	UFUNCTION(BlueprintPure, Category = "Bloodbath|Puppet") UBBInjuryComponent* GetInjury() const { return Injury; }
	UFUNCTION(BlueprintPure, Category = "Bloodbath|Puppet") UBBGoreComponent* GetGore() const { return Gore; }
	/** Same per-part hitboxes as players: weapons hit the puppet through these. */
	UFUNCTION(BlueprintPure, Category = "Bloodbath|Puppet") UBBHitboxComponent* GetHitboxes() const { return Hitboxes; }

	virtual void Tick(float DeltaSeconds) override;

	virtual bool ShouldTickIfViewportsOnly() const override { return true; }

protected:
	UPROPERTY(VisibleAnywhere) TObjectPtr<UPoseableMeshComponent> Body;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UBBInjuryComponent> Injury;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UBBGoreComponent> Gore;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UBBHitboxComponent> Hitboxes;

	virtual void BeginPlay() override;
	UFUNCTION() void HandleSevered(EBBBodyPart Part, FVector Direction);
};
