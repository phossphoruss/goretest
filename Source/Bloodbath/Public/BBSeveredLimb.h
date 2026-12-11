#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "BBInjuryTypes.h"
#include "BBSeveredLimb.generated.h"

class UStaticMeshComponent;
class UStaticMesh;

/**
 * A body part that came off: the piece (plus anything below it) as a physics object that keeps bleeding from the
 * cut end for a while. Cosmetic and local to each machine for now (making it a grabbable, replicated club is a
 * follow-up for the item/grab system).
 */
UCLASS(NotPlaceable)
class BLOODBATH_API ABBSeveredLimb : public AActor
{
	GENERATED_BODY()

public:
	ABBSeveredLimb();

	/** Adds one mesh piece in world space. The first piece becomes the physics root. */
	void AddPiece(UStaticMesh* Mesh, const FTransform& WorldTransform, UMaterialInterface* Material0, UMaterialInterface* Material1);
	/** Flesh cap on the cut end, facing along OutDir. */
	void AddCap(UStaticMesh* CapMesh, const FVector& Location, const FVector& OutDir, float Scale);
	/** Starts physics with a throw. */
	void Launch(const FVector& Velocity, const FVector& AngularDegPerSec);

	/** Holds the limb in a hand (physics off) or lets it go again. */
	UFUNCTION(BlueprintCallable, Category = "Bloodbath|Gore")
	void HoldIn(USceneComponent* Hand, FName Socket);
	UFUNCTION(BlueprintCallable, Category = "Bloodbath|Gore")
	void Release(FVector Velocity);

	UPROPERTY(BlueprintReadOnly, Category = "Bloodbath|Gore") EBBBodyPart Part = EBBBodyPart::HandL;
	/** Seconds the cut end keeps dripping. */
	UPROPERTY(EditAnywhere, Category = "Bloodbath|Gore") float BleedSeconds = 9.f;

	virtual void Tick(float DeltaSeconds) override;
	virtual bool ShouldTickIfViewportsOnly() const override { return true; }

	UStaticMeshComponent* GetRootPiece() const { return RootPiece; }

private:
	UPROPERTY() TObjectPtr<UStaticMeshComponent> RootPiece;
	FVector CutLocal = FVector::ZeroVector;   // cut end in root-piece space
	FVector CutDirLocal = -FVector::UpVector;
	float Age = 0.f, DripAccum = 0.f;
};
