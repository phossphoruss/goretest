#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "BBGoreManager.generated.h"

class UInstancedStaticMeshComponent;
class UStaticMesh;

/**
 * One per world, cosmetic only (each machine runs its own from replicated injury events).
 * Simulates blood droplets on the CPU (gravity + a line trace per drop), renders them through one instanced mesh,
 * and turns landed drops into splats and growing pools on whatever they hit. Fixed budgets keep it VR-cheap:
 * oldest splats are recycled once the budget is full.
 */
UCLASS(NotPlaceable)
class BLOODBATH_API ABBGoreManager : public AActor
{
	GENERATED_BODY()

public:
	ABBGoreManager();

	/** Finds or spawns the manager for this world. */
	static ABBGoreManager* Get(UWorld* World);

	/** Throws Count drops from Origin roughly along Direction (cone half-angle in degrees). */
	UFUNCTION(BlueprintCallable, Category = "Bloodbath|Gore")
	void Spray(FVector Origin, FVector Direction, float Speed, int32 Count, float ConeDegrees = 25.f, float DropSize = 1.f);

	/** Flat splat on a surface. Radius in cm. */
	UFUNCTION(BlueprintCallable, Category = "Bloodbath|Gore")
	void AddSplat(FVector Location, FVector Normal, float Radius);

	/** Pool that spreads out over GrowSeconds (under a downed player or a stump). */
	UFUNCTION(BlueprintCallable, Category = "Bloodbath|Gore")
	void AddPool(FVector Location, FVector Normal, float Radius, float GrowSeconds = 8.f);

	UFUNCTION(BlueprintPure, Category = "Bloodbath|Gore") int32 GetActiveDrops() const { return Drops.Num(); }
	UFUNCTION(BlueprintPure, Category = "Bloodbath|Gore") int32 GetSplatCount() const { return SplatsMade; }

	UPROPERTY(EditAnywhere, Category = "Budget") int32 MaxDrops = 700;
	UPROPERTY(EditAnywhere, Category = "Budget") int32 MaxSplats = 500;
	UPROPERTY(EditAnywhere, Category = "Budget") int32 MaxPools = 24;
	/** Splats stuck to moving things (severed limbs, bodies): they ride along with what they landed on. */
	UPROPERTY(EditAnywhere, Category = "Budget") int32 MaxStuckSplats = 80;
	/** Chance a landed drop leaves a splat (the rest just vanish into the earlier ones). */
	UPROPERTY(EditAnywhere, Category = "Tuning") float SplatChance = 0.55f;
	UPROPERTY(EditAnywhere, Category = "Tuning") float Gravity = 980.f;
	/** Visual size of a drop relative to its 1 cm mesh (readability at arm's length in VR). */
	UPROPERTY(EditAnywhere, Category = "Tuning") float DropScale = 2.2f;

	virtual void Tick(float DeltaSeconds) override;
	virtual bool ShouldTickIfViewportsOnly() const override { return true; }

protected:
	UPROPERTY(VisibleAnywhere) TObjectPtr<USceneComponent> Root;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UInstancedStaticMeshComponent> DropMesh;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UInstancedStaticMeshComponent> SplatMeshA;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UInstancedStaticMeshComponent> SplatMeshB;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UInstancedStaticMeshComponent> PoolMesh;

private:
	struct FDrop { FVector Pos; FVector Vel; float Size; float Age; };
	struct FPool { int32 Instance; FTransform Base; float Radius; float Grow; float Age; };

	TArray<FDrop> Drops;
	TArray<FPool> Pools;
	int32 NextSplat = 0, NextPool = 0, SplatsMade = 0, DropInstances = 0;
	FRandomStream Rng;

	void EnsureInstances();
	FTransform SurfaceTransform(const FVector& Location, const FVector& Normal, float Radius, float Lift) const;
	/** A splat glued to a moving component (and bone), so it moves with it. Recycles the oldest past the budget. */
	void AddStuckSplat(UPrimitiveComponent* On, FName Bone, const FVector& Location, const FVector& Normal, float Radius);
	UPROPERTY(Transient) TArray<TObjectPtr<UStaticMeshComponent>> StuckSplats;
	int32 NextStuck = 0;
};
