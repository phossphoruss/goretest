#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "BBArenaGenerator.generated.h"

class UProceduralMeshComponent;
class UHierarchicalInstancedStaticMeshComponent;
class UPointLightComponent;
class UStaticMesh;
class UStaticMeshComponent;
class UMaterialInterface;

UENUM(BlueprintType)
enum class EBBBiome : uint8 { Forest, DarkWoods, RockyHighland, Meadow };

UENUM(BlueprintType)
enum class EBBLootTier : uint8 { Common, Uncommon, Rare };

/** One district's home village on the arena's outer ring. */
USTRUCT(BlueprintType)
struct FBBDistrictSite
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) int32 District = 0;          // 1-based district number
	UPROPERTY(BlueprintReadOnly) FVector Centre = FVector::ZeroVector;
	UPROPERTY(BlueprintReadOnly) FLinearColor Colour = FLinearColor::White;
};

USTRUCT(BlueprintType)
struct FBBLootSpot
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) FVector Location = FVector::ZeroVector;
	UPROPERTY(BlueprintReadOnly) EBBLootTier Tier = EBBLootTier::Common;
	UPROPERTY(BlueprintReadOnly) bool bInDeadMiddle = false;
};

/** Result of checking a generated arena. Every field must pass before a match may start. */
USTRUCT(BlueprintType)
struct FBBArenaReport
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) int32 Seed = 0;
	UPROPERTY(BlueprintReadOnly) bool bHasDeadMiddle = false;
	UPROPERTY(BlueprintReadOnly) int32 SpawnPoints = 0;
	UPROPERTY(BlueprintReadOnly) int32 BlockedSpawns = 0;
	UPROPERTY(BlueprintReadOnly) int32 Paths = 0;
	UPROPERTY(BlueprintReadOnly) int32 BlockedPathSamples = 0;
	UPROPERTY(BlueprintReadOnly) int32 Instances = 0;
	UPROPERTY(BlueprintReadOnly) int32 RuinSites = 0;
	UPROPERTY(BlueprintReadOnly) int32 Villages = 0;
	UPROPERTY(BlueprintReadOnly) int32 Houses = 0;
	UPROPERTY(BlueprintReadOnly) int32 LootSpots = 0;
	UPROPERTY(BlueprintReadOnly) int32 LootInDeadMiddle = 0;
	/** Order-independent hash of every placed instance: different seeds must give different values. */
	UPROPERTY(BlueprintReadOnly) int64 LayoutHash = 0;

	bool IsValid() const { return bHasDeadMiddle && BlockedSpawns == 0 && SpawnPoints > 0 && BlockedPathSamples == 0; }
	FString ToString() const;
};

/**
 * Builds a new arena from a seed. The server picks the seed and replicates it; every machine runs the
 * same deterministic generation, so clients never invent their own map.
 *
 * Order (THE DEAD MIDDLE is reserved first and always exists at the centre):
 *   1. boundary + Dead Middle reservation   2. district village sites + a route from each to the Dead Middle
 *   3. river   4. terrain heights (Dead Middle basin, village plateaus, carved river, mountain rim)
 *   5. Dead Middle (paved plaza, spawn plinths, monolith, supply crates, pillar ring, gate arches)
 *   6. district villages (houses around a square, well, district-coloured banners)   7. ruin sites
 *   8. woodland: groves and clearings, tree lines along routes, grass/bushes   9. loot   10. validation
 */
UCLASS()
class BLOODBATH_API ABBArenaGenerator : public AActor
{
	GENERATED_BODY()

public:
	ABBArenaGenerator();

	/** Server: set the seed (0 = random) and player count, then build. Clients follow via replication. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Bloodbath|Arena")
	void ServerGenerate(int32 InSeed, int32 InPlayerCount, int32 InDistrictCount = 0);

	/** Deterministic build from the current Seed/PlayerCount. Safe to call again (clears first). */
	UFUNCTION(BlueprintCallable, Category = "Bloodbath|Arena")
	void Generate();

	UFUNCTION(BlueprintCallable, Category = "Bloodbath|Arena")
	FBBArenaReport Validate();

	UFUNCTION(BlueprintPure, Category = "Bloodbath|Arena")
	const TArray<FTransform>& GetSpawnPoints() const { return SpawnPoints; }

	UFUNCTION(BlueprintPure, Category = "Bloodbath|Arena")
	const TArray<FBBLootSpot>& GetLootSpots() const { return LootSpots; }

	UFUNCTION(BlueprintPure, Category = "Bloodbath|Arena")
	float GetHeightAt(float X, float Y) const;

	UFUNCTION(BlueprintPure, Category = "Bloodbath|Arena")
	EBBBiome GetBiomeAt(float X, float Y) const;

	UFUNCTION(BlueprintPure, Category = "Bloodbath|Arena")
	int32 GetSeed() const { return Seed; }

	UFUNCTION(BlueprintPure, Category = "Bloodbath|Arena")
	float GetDeadMiddleRadius() const { return DeadMiddleRadius; }

	UFUNCTION(BlueprintPure, Category = "Bloodbath|Arena")
	const TArray<FBBDistrictSite>& GetDistricts() const { return Districts; }

	/** Muted, distinct colour per district (1-based). */
	UFUNCTION(BlueprintPure, Category = "Bloodbath|Arena")
	static FLinearColor GetDistrictColour(int32 District);

	// ---- Layout tuning (cm) ----
	UPROPERTY(EditAnywhere, Category = "Arena") float HalfSize = 32000.f;
	UPROPERTY(EditAnywhere, Category = "Arena") int32 TerrainCells = 96;
	UPROPERTY(EditAnywhere, Category = "Arena") float DeadMiddleRadius = 4500.f;
	UPROPERTY(EditAnywhere, Category = "Arena") float PlinthRingRadius = 2200.f;
	/** Heart Tree lantern lights (candelas, cm). */
	UPROPERTY(EditAnywhere, Category = "Arena") float LanternIntensity = 40.f;
	UPROPERTY(EditAnywhere, Category = "Arena") float LanternRadius = 1200.f;
	UPROPERTY(EditAnywhere, Category = "Arena") float WaterLevel = -250.f;
	UPROPERTY(EditAnywhere, Category = "Arena") float VillageRadius = 2600.f;
	UPROPERTY(EditAnywhere, Category = "Arena") float PathClearance = 550.f;
	UPROPERTY(EditAnywhere, Category = "Arena") float TreeSpacing = 1800.f;

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

protected:
	virtual void BeginPlay() override;
	virtual void OnConstruction(const FTransform& Transform) override;

	UPROPERTY(ReplicatedUsing = OnRep_Seed, EditAnywhere, Category = "Arena") int32 Seed = 0;
	UPROPERTY(Replicated, EditAnywhere, Category = "Arena") int32 PlayerCount = 30;
	UPROPERTY(Replicated, EditAnywhere, Category = "Arena") int32 DistrictCount = 10;
	/** Build in the editor when placed/changed (preview). */
	UPROPERTY(EditAnywhere, Category = "Arena") bool bPreviewInEditor = false;

	UFUNCTION() void OnRep_Seed();

	UPROPERTY(VisibleAnywhere) TObjectPtr<UProceduralMeshComponent> Terrain;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Water;

	// ---- Assets (defaults point at /Game/Bloodbath/Environment) ----
	UPROPERTY(EditAnywhere, Category = "Assets") TArray<TObjectPtr<UStaticMesh>> GreenTrees;
	UPROPERTY(EditAnywhere, Category = "Assets") TArray<TObjectPtr<UStaticMesh>> DarkTrees;
	UPROPERTY(EditAnywhere, Category = "Assets") TArray<TObjectPtr<UStaticMesh>> Bushes;
	UPROPERTY(EditAnywhere, Category = "Assets") TObjectPtr<UStaticMesh> Grass;
	UPROPERTY(EditAnywhere, Category = "Assets") TObjectPtr<UStaticMesh> GrassTall;
	UPROPERTY(EditAnywhere, Category = "Assets") TObjectPtr<UStaticMesh> GrassFlowers;
	UPROPERTY(EditAnywhere, Category = "Assets") TArray<TObjectPtr<UStaticMesh>> Houses;
	UPROPERTY(EditAnywhere, Category = "Assets") TObjectPtr<UStaticMesh> Fence;
	UPROPERTY(EditAnywhere, Category = "Assets") TObjectPtr<UStaticMesh> Well;
	UPROPERTY(EditAnywhere, Category = "Assets") TObjectPtr<UStaticMesh> BannerPole;
	UPROPERTY(EditAnywhere, Category = "Assets") TObjectPtr<UStaticMesh> LanternPost;
	UPROPERTY(EditAnywhere, Category = "Assets") TObjectPtr<UStaticMesh> Plaza;
	UPROPERTY(EditAnywhere, Category = "Assets") TObjectPtr<UStaticMesh> Log;
	UPROPERTY(EditAnywhere, Category = "Assets") TObjectPtr<UStaticMesh> Stump;
	UPROPERTY(EditAnywhere, Category = "Assets") TArray<TObjectPtr<UStaticMesh>> RuinWalls;
	UPROPERTY(EditAnywhere, Category = "Assets") TObjectPtr<UStaticMesh> Arch;
	UPROPERTY(EditAnywhere, Category = "Assets") TObjectPtr<UStaticMesh> Crate;
	UPROPERTY(EditAnywhere, Category = "Assets") TObjectPtr<UStaticMesh> Plinth;
	UPROPERTY(EditAnywhere, Category = "Assets") TObjectPtr<UStaticMesh> Monolith;
	/** The Heart Tree: the huge climbable tree in the centre of the Dead Middle (falls back to the monolith). */
	UPROPERTY(EditAnywhere, Category = "Assets") TObjectPtr<UStaticMesh> HeartTree;
	/** The centre landmark actually used (HeartTree, else Monolith). */
	UStaticMesh* CentreLandmark() const { return HeartTree ? HeartTree.Get() : Monolith.Get(); }
	UPROPERTY(EditAnywhere, Category = "Assets") TObjectPtr<UMaterialInterface> TerrainMaterial;
	UPROPERTY(EditAnywhere, Category = "Assets") TObjectPtr<UMaterialInterface> WaterMaterial;

private:
	struct FPolyline { TArray<FVector2D> Points; };

	void Clear();
	void BuildDistrictSites(FRandomStream& R);
	void BuildVillages(FRandomStream& R);
	void BuildRiver(FRandomStream& R);
	void BuildTerrain();
	void BuildDeadMiddle(FRandomStream& R);
	void BuildRuins(FRandomStream& R);
	void Scatter(FRandomStream& R);

	int32 AddInstance(UStaticMesh* Mesh, const FVector& Loc, float Yaw, float Scale, bool bCollide = true, float CullDistance = 0.f, int32 CustomFloats = 0);
	float ForestDensity(const FVector2D& P) const;
	float DistToPolyline(const FPolyline& P, const FVector2D& Q) const;
	float DistToRoutes(const FVector2D& Q) const;
	float RawHeight(float X, float Y) const;
	FLinearColor GroundColour(float X, float Y, float Z, float Slope) const;
	bool IsReserved(const FVector2D& Q, float Radius) const;

	UPROPERTY(Transient) TMap<TObjectPtr<UStaticMesh>, TObjectPtr<UHierarchicalInstancedStaticMeshComponent>> Instancers;
	UPROPERTY(Transient) TArray<TObjectPtr<UPointLightComponent>> LanternLights;

	/** Corner heights of the terrain grid ((TerrainCells+1)^2), filled by BuildTerrain; GetHeightAt reads it. */
	TArray<float> HeightGrid;
	UPROPERTY(Transient) TObjectPtr<class UTexture2D> GroundTexture;
	UPROPERTY(EditAnywhere, Category = "Arena") int32 GroundTextureSize = 512;
	void BuildGroundTexture();

	TArray<FPolyline> Routes;
	FPolyline River;
	FVector2D NoiseOffset;
	int32 BiomeRotation = 0;
	EBBBiome QuadrantBiomes[4] = {};
	TArray<FVector4> Reserved;      // x, y, radius (no scatter inside)
	TArray<FVector2D> TreePoints;   // for spacing
	TArray<FTransform> SpawnPoints;
	TArray<FBBLootSpot> LootSpots;
	int32 RuinSites = 0;
	int32 HouseCount = 0;
	TArray<FBBDistrictSite> Districts;
	int64 LayoutHash = 0;
	int32 InstanceCount = 0;
	int32 GeneratedSeed = INDEX_NONE;
};
