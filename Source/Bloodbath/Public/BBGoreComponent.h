#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "BBInjuryTypes.h"
#include "BBGoreComponent.generated.h"

class USkinnedMeshComponent;
class UStaticMesh;
class UStaticMeshComponent;
class UBBInjuryComponent;
class ABBSeveredLimb;
class UDecalComponent;
class UMaterialInterface;

/**
 * Visual side of the injury system, on every machine. Listens to the owner's UBBInjuryComponent:
 *  - a hit sprays blood from the impact point (more for cuts and tears than for blunt hits),
 *  - a bleeding part drips blood under it at a rate set by its bleed rate,
 *  - a severed part is hidden on the body, a flesh-and-bone cap closes the stump, the piece (and everything
 *    below it) flies off as an ABBSeveredLimb, and the stump spurts in heartbeat pulses that weaken over time,
 *  - a downed or dead player leaves a growing pool.
 * Purely cosmetic: it never changes gameplay state.
 */
UCLASS(ClassGroup = (Bloodbath), meta = (BlueprintSpawnableComponent))
class BLOODBATH_API UBBGoreComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UBBGoreComponent();

	/** The body mesh to cut. Found automatically on the owner if not set. */
	UFUNCTION(BlueprintCallable, Category = "Bloodbath|Gore")
	void SetBodyMesh(USkinnedMeshComponent* InMesh) { Mesh = InMesh; }

	/** Takes a part off visually (and everything below it). Returns the flying piece. Normally driven by the
	 *  injury component; callable directly for cinematics and tests. Force is the throw speed in cm/s. */
	UFUNCTION(BlueprintCallable, Category = "Bloodbath|Gore")
	ABBSeveredLimb* SeverPart(EBBBodyPart Part, FVector Direction, float Force = 350.f);

	UFUNCTION(BlueprintPure, Category = "Bloodbath|Gore")
	bool IsPartGone(EBBBodyPart Part) const { return bGone[(int32)Part]; }

	UFUNCTION(BlueprintPure, Category = "Bloodbath|Gore")
	ABBSeveredLimb* GetLastSeveredLimb() const { return LastLimb.Get(); }

	UFUNCTION(BlueprintPure, Category = "Bloodbath|Gore")
	FName GetBoneForPart(EBBBodyPart Part) const;

	/** Blood burst at a wound (cinematics/tests; hits call this automatically). */
	UFUNCTION(BlueprintCallable, Category = "Bloodbath|Gore")
	void Burst(FVector Location, FVector Direction, float Amount);

	// ---- Assets / tuning ----
	UPROPERTY(EditAnywhere, Category = "Gore") TMap<EBBBodyPart, FName> PartBones;
	UPROPERTY(EditAnywhere, Category = "Gore") TMap<EBBBodyPart, TObjectPtr<UStaticMesh>> PieceMeshes;
	UPROPERTY(EditAnywhere, Category = "Gore") TObjectPtr<UStaticMesh> StumpCapMesh;
	/** PieceMeshes are whole closed limbs from each joint down (Tools/blender/build_gore_pieces.py), not single parts. */
	UPROPERTY(EditAnywhere, Category = "Gore") bool SolidPieces = true;
	/** Seconds between arterial pulses from a fresh stump. */
	UPROPERTY(EditAnywhere, Category = "Gore") float PulseInterval = 0.45f;
	/** How long a stump keeps pulsing (it then dribbles while the injury says it still bleeds). */
	UPROPERTY(EditAnywhere, Category = "Gore") float PulseSeconds = 12.f;
	/** Wound mark projected on the skin at each hit (deferred decal; params Color, Kind 0 = cut, 1 = round). */
	UPROPERTY(EditAnywhere, Category = "Gore") TObjectPtr<UMaterialInterface> WoundDecalMaterial;
	/** Most wound marks one body keeps (oldest reused). */
	UPROPERTY(EditAnywhere, Category = "Gore") int32 MaxWounds = 32;
	UFUNCTION(BlueprintPure, Category = "Bloodbath|Gore") int32 GetWoundCount() const { return Wounds.Num(); }
	/** Drops per second per unit of bleed rate (fraction of blood/s) for ordinary wounds. */
	UPROPERTY(EditAnywhere, Category = "Gore") float DripsPerBleed = 900.f;

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

protected:
	virtual void BeginPlay() override;

private:
	UPROPERTY() TObjectPtr<USkinnedMeshComponent> Mesh;
	UPROPERTY() TObjectPtr<UBBInjuryComponent> Injury;
	TWeakObjectPtr<ABBSeveredLimb> LastLimb;

	struct FWound { TObjectPtr<UDecalComponent> Decal; EBBBodyPart Part = EBBBodyPart::Torso; float Damage = 0.f; FVector Local = FVector::ZeroVector; };
	UPROPERTY(Transient) TArray<TObjectPtr<UDecalComponent>> WoundDecals;   // keeps them alive (GC)
	TArray<FWound> Wounds;
	int32 NextWound = 0;
	void AddWound(EBBBodyPart Part, FVector Point, FVector Direction, float Damage, EBBDamageKind Kind);
	struct FStump { EBBBodyPart Part; float Age; float NextPulse; };
	TArray<FStump> Stumps;
	bool bGone[(int32)EBBBodyPart::MAX] = {};
	float DripAccum[(int32)EBBBodyPart::MAX] = {};
	bool bPooled = false;

	UFUNCTION() void HandleSevered(EBBBodyPart Part, FVector Direction);
	UFUNCTION() void HandleHitFX(EBBBodyPart Part, FVector Point, FVector Direction, float Damage, EBBDamageKind Kind);
	UFUNCTION() void HandleVital(EBBVitalState NewState);

	USkinnedMeshComponent* ResolveMesh();
	/** Joint location and the outward direction of the part (from its joint toward its tip). */
	bool GetJoint(EBBBodyPart Part, FVector& OutLocation, FVector& OutDir);
	void HideBone(FName Bone);
	float CapScale(EBBBodyPart Part) const;
};
