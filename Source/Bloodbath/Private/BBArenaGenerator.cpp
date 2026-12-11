#include "BBArenaGenerator.h"
#include "ProceduralMeshComponent.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/Texture2D.h"
#include "Net/UnrealNetwork.h"
#include "UObject/ConstructorHelpers.h"
#include "Components/PointLightComponent.h"
#include "Engine/StaticMeshSocket.h"

DEFINE_LOG_CATEGORY_STATIC(LogBBArena, Log, All);

FString FBBArenaReport::ToString() const
{
	return FString::Printf(TEXT("seed=%d valid=%d deadMiddle=%d spawns=%d blockedSpawns=%d paths=%d blockedPathSamples=%d instances=%d ruins=%d villages=%d houses=%d loot=%d lootInDM=%d hash=%lld"),
		Seed, IsValid(), bHasDeadMiddle, SpawnPoints, BlockedSpawns, Paths, BlockedPathSamples, Instances, RuinSites, Villages, Houses, LootSpots, LootInDeadMiddle, LayoutHash);
}

namespace
{
	const TCHAR* EnvDir = TEXT("/Game/Bloodbath/Environment/Meshes/");

	UStaticMesh* FindMesh(const TCHAR* Name)
	{
		const FString Path = FString(EnvDir) + Name + TEXT(".") + Name;
		ConstructorHelpers::FObjectFinder<UStaticMesh> F(*Path);
		return F.Object;
	}

	template <typename T>
	T* Pick(FRandomStream& R, const TArray<TObjectPtr<T>>& A) { return A.Num() ? A[R.RandHelper(A.Num())].Get() : nullptr; }
}

ABBArenaGenerator::ABBArenaGenerator()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;
	bAlwaysRelevant = true;

	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	// Static root: the ~2,000 static instanced props attach to it (static under movable spams PIE warnings).
	RootComponent->SetMobility(EComponentMobility::Static);
	Terrain = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("Terrain"));
	Terrain->SetupAttachment(RootComponent);
	Terrain->bUseAsyncCooking = false; // collision must exist before spawn validation
	Terrain->SetCollisionProfileName(TEXT("BlockAll"));

	Water = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Water"));
	Water->SetupAttachment(RootComponent);
	Water->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Water->SetCastShadow(false);
	static ConstructorHelpers::FObjectFinder<UStaticMesh> PlaneMesh(TEXT("/Engine/BasicShapes/Plane.Plane"));
	Water->SetStaticMesh(PlaneMesh.Object);

	GreenTrees = { FindMesh(TEXT("SM_GiantTree_A")), FindMesh(TEXT("SM_GiantTree_B")), FindMesh(TEXT("SM_GiantTree_C")) };
	DarkTrees = { FindMesh(TEXT("SM_GiantTree_Dark")), FindMesh(TEXT("SM_GiantTree_Dry")) };
	Bushes = { FindMesh(TEXT("SM_Bush_A")), FindMesh(TEXT("SM_Bush_B")) };
	Grass = FindMesh(TEXT("SM_GrassClump"));
	GrassTall = FindMesh(TEXT("SM_GrassTall"));
	GrassFlowers = FindMesh(TEXT("SM_GrassFlowers"));
	Houses = { FindMesh(TEXT("SM_House_A")), FindMesh(TEXT("SM_House_B")), FindMesh(TEXT("SM_House_Tall")), FindMesh(TEXT("SM_Cottage")) };
	Fence = FindMesh(TEXT("SM_Fence"));
	Well = FindMesh(TEXT("SM_Well"));
	BannerPole = FindMesh(TEXT("SM_BannerPole"));
	LanternPost = FindMesh(TEXT("SM_LanternPost"));
	Plaza = FindMesh(TEXT("SM_Plaza"));
	Log = FindMesh(TEXT("SM_Log"));
	Stump = FindMesh(TEXT("SM_Stump"));
	RuinWalls = { FindMesh(TEXT("SM_RuinWall_A")), FindMesh(TEXT("SM_RuinWall_B")), FindMesh(TEXT("SM_RuinWall_C")) };
	Arch = FindMesh(TEXT("SM_Arch"));
	Crate = FindMesh(TEXT("SM_Crate"));
	Plinth = FindMesh(TEXT("SM_Plinth"));
	Monolith = FindMesh(TEXT("SM_Monolith"));
	HeartTree = FindMesh(TEXT("SM_GiantTree_Heart"));

	static ConstructorHelpers::FObjectFinder<UMaterialInterface> TerrainMat(TEXT("/Game/Bloodbath/Environment/Materials/M_TerrainTex.M_TerrainTex"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> WaterMat(TEXT("/Game/Bloodbath/Environment/Materials/M_Water.M_Water"));
	TerrainMaterial = TerrainMat.Object;
	WaterMaterial = WaterMat.Object;
}

void ABBArenaGenerator::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ABBArenaGenerator, Seed);
	DOREPLIFETIME(ABBArenaGenerator, PlayerCount);
	DOREPLIFETIME(ABBArenaGenerator, DistrictCount);
}

void ABBArenaGenerator::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
#if WITH_EDITOR
	if (bPreviewInEditor && GetWorld() && !GetWorld()->IsGameWorld()) Generate();
#endif
}

void ABBArenaGenerator::BeginPlay()
{
	Super::BeginPlay();
	// Server builds from its seed (a match manager may call ServerGenerate again); clients wait for OnRep_Seed.
	if (HasAuthority() && Seed != 0 && (Seed != GeneratedSeed || SpawnPoints.Num() == 0)) Generate(); // skip if already built for this seed
}

FLinearColor ABBArenaGenerator::GetDistrictColour(int32 District)
{
	static const FLinearColor Colours[] = {
		{0.42f, 0.06f, 0.05f}, {0.07f, 0.17f, 0.36f}, {0.36f, 0.29f, 0.06f}, {0.09f, 0.26f, 0.10f}, {0.26f, 0.10f, 0.31f},
		{0.40f, 0.17f, 0.04f}, {0.05f, 0.27f, 0.27f}, {0.34f, 0.33f, 0.30f}, {0.06f, 0.06f, 0.06f}, {0.38f, 0.13f, 0.20f},
		{0.18f, 0.22f, 0.05f}, {0.15f, 0.09f, 0.05f} };
	return Colours[FMath::Max(District - 1, 0) % UE_ARRAY_COUNT(Colours)];
}

void ABBArenaGenerator::ServerGenerate(int32 InSeed, int32 InPlayerCount, int32 InDistrictCount)
{
	if (!HasAuthority()) return;
	Seed = InSeed != 0 ? InSeed : FMath::RandRange(1, MAX_int32 - 1);
	PlayerCount = FMath::Clamp(InPlayerCount, 1, 64);
	DistrictCount = InDistrictCount > 0 ? FMath::Clamp(InDistrictCount, 2, 12) : FMath::Clamp(FMath::DivideAndRoundUp(PlayerCount, 3), 2, 12);
	Generate();
}

void ABBArenaGenerator::OnRep_Seed()
{
	if (Seed != 0 && Seed != GeneratedSeed) Generate();
}

void ABBArenaGenerator::Clear()
{
	for (auto& Pair : Instancers)
	{
		if (Pair.Value) Pair.Value->DestroyComponent();
	}
	Instancers.Reset();
	for (UPointLightComponent* L : LanternLights) if (L) L->DestroyComponent();
	LanternLights.Reset();
	Terrain->ClearAllMeshSections();
	Routes.Reset();
	HeightGrid.Reset();
	River.Points.Reset();
	Reserved.Reset();
	TreePoints.Reset();
	SpawnPoints.Reset();
	LootSpots.Reset();
	RuinSites = 0;
	HouseCount = 0;
	Districts.Reset();
	LayoutHash = 0;
	InstanceCount = 0;
}

void ABBArenaGenerator::Generate()
{
	Clear();
	FRandomStream R(Seed);
	NoiseOffset = FVector2D(R.FRandRange(-500.f, 500.f), R.FRandRange(-500.f, 500.f));
	BiomeRotation = R.RandHelper(4);
	EBBBiome Order[4] = { EBBBiome::Forest, EBBBiome::DarkWoods, EBBBiome::RockyHighland, EBBBiome::Meadow };
	for (int32 i = 3; i > 0; --i) Swap(Order[i], Order[R.RandHelper(i + 1)]);
	for (int32 i = 0; i < 4; ++i) QuadrantBiomes[i] = Order[i];

	// 1. The Dead Middle is reserved before anything else exists.
	Reserved.Add(FVector4(0, 0, DeadMiddleRadius * 1.15f, 0));
	BuildDistrictSites(R);
	BuildRiver(R);
	BuildTerrain();
	BuildDeadMiddle(R);
	BuildVillages(R);
	BuildRuins(R);
	Scatter(R);

	if (Water && Water->GetStaticMesh())
	{
		const float S = HalfSize * 2.f / 100.f; // engine plane is 100x100
		Water->SetRelativeLocation(FVector(0, 0, WaterLevel));
		Water->SetRelativeScale3D(FVector(S, S, 1.f));
		if (WaterMaterial) Water->SetMaterial(0, WaterMaterial);
	}
	GeneratedSeed = Seed;
	UE_LOG(LogBBArena, Log, TEXT("Arena generated: seed %d, %d players, %d instances, %d ruin sites, %d loot spots"),
		Seed, PlayerCount, InstanceCount, RuinSites, LootSpots.Num());
}

// ------------------------------------------------------------------ geometry helpers

float ABBArenaGenerator::DistToPolyline(const FPolyline& P, const FVector2D& Q) const
{
	float Best = TNumericLimits<float>::Max();
	for (int32 i = 0; i + 1 < P.Points.Num(); ++i)
	{
		const FVector2D A = P.Points[i], B = P.Points[i + 1];
		const FVector2D AB = B - A;
		const float T = FMath::Clamp(FVector2D::DotProduct(Q - A, AB) / FMath::Max(AB.SizeSquared(), 1.f), 0.f, 1.f);
		Best = FMath::Min(Best, FVector2D::Distance(Q, A + AB * T));
	}
	return Best;
}

float ABBArenaGenerator::DistToRoutes(const FVector2D& Q) const
{
	float Best = TNumericLimits<float>::Max();
	for (const FPolyline& P : Routes) Best = FMath::Min(Best, DistToPolyline(P, Q));
	return Best;
}

bool ABBArenaGenerator::IsReserved(const FVector2D& Q, float Radius) const
{
	for (const FVector4& Rz : Reserved)
	{
		if (FVector2D::DistSquared(Q, FVector2D(Rz.X, Rz.Y)) < FMath::Square(Rz.Z + Radius)) return true;
	}
	return false;
}

EBBBiome ABBArenaGenerator::GetBiomeAt(float X, float Y) const
{
	const float A = FMath::Atan2(Y, X) + PI; // 0..2pi
	const int32 Q = FMath::Clamp(int32(A / HALF_PI), 0, 3);
	return QuadrantBiomes[(Q + BiomeRotation) % 4];
}

float ABBArenaGenerator::RawHeight(float X, float Y) const
{
	const FVector2D P(X, Y);
	float H = 200.f
		+ FMath::PerlinNoise2D(P / 12000.f + NoiseOffset) * 900.f
		+ FMath::PerlinNoise2D(P / 4000.f + NoiseOffset * 1.7f) * 260.f
		+ FMath::PerlinNoise2D(P / 1500.f + NoiseOffset * 2.3f) * 60.f;
	if (GetBiomeAt(X, Y) == EBBBiome::RockyHighland)
	{
		H += FMath::Abs(FMath::PerlinNoise2D(P / 6000.f + NoiseOffset * 0.6f)) * 1200.f; // ridges
	}

	const float Rad = P.Size();
	// Routes are gentler so they stay walkable.
	const float DRoute = DistToRoutes(P);
	H = FMath::Lerp(H, 120.f + FMath::PerlinNoise2D(P / 12000.f + NoiseOffset) * 500.f, 0.6f * (1.f - FMath::SmoothStep(300.f, 1400.f, DRoute)));
	// Each district village sits on a gentle plateau.
	for (const FBBDistrictSite& D : Districts)
	{
		const float W = 1.f - FMath::SmoothStep(VillageRadius, VillageRadius * 1.7f, float(FVector2D::Distance(P, FVector2D(D.Centre))));
		if (W > 0.f) H = FMath::Lerp(H, float(D.Centre.Z), W);
	}
	// Mountain rim closes the arena.
	H += FMath::SmoothStep(HalfSize * 0.74f, HalfSize * 0.98f, Rad) * 5500.f;
	// River channel (shallow, wadeable), not cut through the rim.
	if (River.Points.Num() > 1)
	{
		const float Carve = (1.f - FMath::SmoothStep(450.f, 1800.f, DistToPolyline(River, P))) * (1.f - FMath::SmoothStep(HalfSize * 0.68f, HalfSize * 0.8f, Rad));
		H = FMath::Lerp(H, WaterLevel - 90.f, Carve);
	}
	// The Dead Middle: a flat open basin at z=0, blending out to the surroundings.
	H = FMath::Lerp(0.f, H, FMath::SmoothStep(DeadMiddleRadius * 1.05f, DeadMiddleRadius * 1.9f, Rad));
	return H;
}

float ABBArenaGenerator::GetHeightAt(float X, float Y) const
{
	// Exactly matches the triangulated terrain so props sit on the visible surface.
	const float Cell = HalfSize * 2.f / TerrainCells;
	const float GX = FMath::Clamp((X + HalfSize) / Cell, 0.f, float(TerrainCells) - 0.001f);
	const float GY = FMath::Clamp((Y + HalfSize) / Cell, 0.f, float(TerrainCells) - 0.001f);
	const int32 IX = FMath::FloorToInt(GX), IY = FMath::FloorToInt(GY);
	const float FX = GX - IX, FY = GY - IY;
	const int32 Stride = TerrainCells + 1;
	const bool bGrid = HeightGrid.Num() == Stride * Stride;
	auto Corner = [&](int32 CX, int32 CY) { return bGrid ? HeightGrid[CY * Stride + CX] : RawHeight(-HalfSize + CX * Cell, -HalfSize + CY * Cell); };
	const float H00 = Corner(IX, IY), H10 = Corner(IX + 1, IY), H01 = Corner(IX, IY + 1), H11 = Corner(IX + 1, IY + 1);
	return FX >= FY ? H00 + FX * (H10 - H00) + FY * (H11 - H10)
	                : H00 + FY * (H01 - H00) + FX * (H11 - H01);
}

FLinearColor ABBArenaGenerator::GroundColour(float X, float Y, float Z, float Slope) const
{
	const FVector2D P(X, Y);
	FLinearColor C;
	switch (GetBiomeAt(X, Y))
	{
	case EBBBiome::Forest:        C = FLinearColor(0.075f, 0.13f, 0.04f); break;
	case EBBBiome::DarkWoods:     C = FLinearColor(0.055f, 0.085f, 0.04f); break;
	case EBBBiome::RockyHighland: C = FLinearColor(0.07f, 0.075f, 0.04f); break;
	default:                      C = FLinearColor(0.13f, 0.17f, 0.05f); break;
	}
	// Gentle large-scale variation so the ground isn't one flat colour.
	C *= 0.85f + 0.3f * (0.5f + 0.5f * FMath::PerlinNoise2D(P / 3000.f + NoiseOffset * 3.1f));
	const FLinearColor Rock(0.062f, 0.058f, 0.05f), Dirt(0.11f, 0.075f, 0.045f), Mud(0.05f, 0.04f, 0.03f), Ash(0.06f, 0.055f, 0.045f);
	C = FMath::Lerp(C, Rock, FMath::SmoothStep(0.35f, 0.7f, Slope));
	C = FMath::Lerp(C, Rock, FMath::SmoothStep(1200.f, 2500.f, Z));
	C = FMath::Lerp(C, Dirt, 1.f - FMath::SmoothStep(150.f, 450.f, DistToRoutes(P)));
	C = FMath::Lerp(C, Mud, 1.f - FMath::SmoothStep(WaterLevel + 20.f, WaterLevel + 160.f, Z));
	C = FMath::Lerp(Ash, C, FMath::SmoothStep(DeadMiddleRadius * 0.95f, DeadMiddleRadius * 1.25f, float(P.Size())));
	C.A = 1.f;
	return C;
}

// ------------------------------------------------------------------ build steps

void ABBArenaGenerator::BuildDistrictSites(FRandomStream& R)
{
	// Villages sit on the outer ring, evenly spread with some irregularity; each has one road to the centre.
	const int32 N = FMath::Max(DistrictCount, 2);
	const float Base = R.FRandRange(0.f, 2.f * PI);
	for (int32 i = 0; i < N; ++i)
	{
		const float A = Base + 2.f * PI * i / N + R.FRandRange(-0.18f, 0.18f) * (2.f * PI / N);
		const float Rad = R.FRandRange(0.54f, 0.62f) * HalfSize;
		const FVector2D C = FVector2D(FMath::Cos(A), FMath::Sin(A)) * Rad;
		FBBDistrictSite D;
		D.District = i + 1;
		D.Colour = GetDistrictColour(i + 1);
		D.Centre = FVector(C.X, C.Y, 140.f + FMath::PerlinNoise2D(C / 12000.f + NoiseOffset) * 450.f);
		Districts.Add(D);
		Reserved.Add(FVector4(C.X, C.Y, VillageRadius * 1.5f, 0)); // giant canopies must not shade the village

		// Road: leaves the Dead Middle and meanders out to the village square.
		const FVector2D Start = FVector2D(FMath::Cos(A), FMath::Sin(A)) * DeadMiddleRadius * 0.8f;
		const FVector2D Dir = (C - Start).GetSafeNormal();
		const FVector2D Perp(-Dir.Y, Dir.X);
		const float Amp = R.FRandRange(600.f, 1600.f), Phase = R.FRandRange(0.f, 6.28f), Waves = R.FRandRange(1.f, 2.2f);
		FPolyline P;
		for (int32 s = 0; s <= 16; ++s)
		{
			const float T = s / 16.f;
			// Ends at the edge of the village square, not on the well.
			const FVector2D End = C - C.GetSafeNormal() * 800.f;
			P.Points.Add(FMath::Lerp(Start, End, T) + Perp * FMath::Sin(T * PI * Waves + Phase) * Amp * FMath::Sin(T * PI));
		}
		Routes.Add(MoveTemp(P));
	}
}

void ABBArenaGenerator::BuildRiver(FRandomStream& R)
{
	if (R.FRand() > 0.75f) return; // some arenas are dry
	const float A = R.FRandRange(0.f, 2.f * PI);
	const FVector2D Dir(FMath::Cos(A), FMath::Sin(A));
	const FVector2D Perp(-Dir.Y, Dir.X);
	const float Offset = R.FRandRange(0.38f, 0.55f) * HalfSize * (R.FRand() < 0.5f ? -1.f : 1.f);
	const float Phase = R.FRandRange(0.f, 6.28f);
	for (int32 s = 0; s <= 24; ++s)
	{
		const float T = FMath::Lerp(-1.1f, 1.1f, s / 24.f);
		const float Wiggle = FMath::Sin(T * 5.f + Phase) * 1800.f;
		River.Points.Add(Dir * (T * HalfSize) + Perp * (Offset + Wiggle));
	}
}

void ABBArenaGenerator::BuildTerrain()
{
	const int32 N = TerrainCells;
	const float Cell = HalfSize * 2.f / N;

	// Heights at grid corners (computed once).
	TArray<float>& Grid = HeightGrid;
	Grid.SetNumUninitialized((N + 1) * (N + 1));
	for (int32 y = 0; y <= N; ++y)
		for (int32 x = 0; x <= N; ++x)
			Grid[y * (N + 1) + x] = RawHeight(-HalfSize + x * Cell, -HalfSize + y * Cell);
	auto V = [&](int32 x, int32 y) { return FVector(-HalfSize + x * Cell, -HalfSize + y * Cell, Grid[y * (N + 1) + x]); };

	TArray<FVector> Verts; TArray<int32> Tris; TArray<FVector> Normals; TArray<FLinearColor> Colours; TArray<FVector2D> UVs;
	Verts.Reserve(N * N * 6); Tris.Reserve(N * N * 6); Normals.Reserve(N * N * 6); Colours.Reserve(N * N * 6);

	auto AddTri = [&](const FVector& A, const FVector& B, const FVector& C)
	{
		FVector Nrm = FVector::CrossProduct(B - A, C - A).GetSafeNormal();
		FVector P1 = B, P2 = C;
		if (Nrm.Z < 0.f) { Swap(P1, P2); Nrm = -Nrm; }
		const FVector Mid = (A + P1 + P2) / 3.f;
		const FLinearColor Col = GroundColour(Mid.X, Mid.Y, Mid.Z, 1.f - Nrm.Z);
		const int32 Base = Verts.Num();
		// Winding verified in-editor with a one-sided material: A, P2, P1 faces up (A, P1, P2 is culled from above).
		Verts.Add(A); Verts.Add(P2); Verts.Add(P1);
		for (int32 k = 0; k < 3; ++k) { Normals.Add(Nrm); Colours.Add(Col); Tris.Add(Base + k); UVs.Add(FVector2D(Verts[Base + k].X, Verts[Base + k].Y) / 1000.f); }
	};

	for (int32 y = 0; y < N; ++y)
	{
		for (int32 x = 0; x < N; ++x)
		{
			// Same diagonal split as GetHeightAt: (00,10,11) and (00,11,01).
			AddTri(V(x, y), V(x + 1, y), V(x + 1, y + 1));
			AddTri(V(x, y), V(x + 1, y + 1), V(x, y + 1));
		}
	}
	Terrain->CreateMeshSection_LinearColor(0, Verts, Tris, Normals, UVs, Colours, TArray<FProcMeshTangent>(), true);
	BuildGroundTexture();
}

void ABBArenaGenerator::BuildGroundTexture()
{
	// Ground colour painted into a texture over the whole arena (biomes, dirt roads, mud, the paved middle).
	// Smoother than per-triangle colour and independent of procedural-mesh vertex colour support.
	const int32 Res = FMath::Clamp(GroundTextureSize, 64, 2048);
	const float Texel = HalfSize * 2.f / Res;
	TArray<FColor> Pixels;
	Pixels.SetNumUninitialized(Res * Res);
	for (int32 j = 0; j < Res; ++j)
	{
		for (int32 i = 0; i < Res; ++i)
		{
			const float X = -HalfSize + (i + 0.5f) * Texel, Y = -HalfSize + (j + 0.5f) * Texel;
			const float Z = GetHeightAt(X, Y);
			const float Sx = GetHeightAt(X + Texel, Y) - GetHeightAt(X - Texel, Y);
			const float Sy = GetHeightAt(X, Y + Texel) - GetHeightAt(X, Y - Texel);
			const float Slope = 1.f - FVector(-Sx, -Sy, 4.f * Texel).GetSafeNormal().Z;
			Pixels[j * Res + i] = GroundColour(X, Y, Z, Slope).ToFColor(true);
		}
	}
	GroundTexture = UTexture2D::CreateTransient(Res, Res, PF_B8G8R8A8, TEXT("BBGroundColour"));
	GroundTexture->SRGB = true;
	GroundTexture->Filter = TF_Bilinear;
	GroundTexture->AddressX = TA_Clamp;
	GroundTexture->AddressY = TA_Clamp;
	FTexture2DMipMap& Mip = GroundTexture->GetPlatformData()->Mips[0];
	void* Data = Mip.BulkData.Lock(LOCK_READ_WRITE);
	FMemory::Memcpy(Data, Pixels.GetData(), Pixels.Num() * sizeof(FColor));
	Mip.BulkData.Unlock();
	GroundTexture->UpdateResource();

	if (TerrainMaterial)
	{
		UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(TerrainMaterial, this);
		MID->SetTextureParameterValue(TEXT("GroundTex"), GroundTexture);
		MID->SetScalarParameterValue(TEXT("HalfSize"), HalfSize);
		Terrain->SetMaterial(0, MID);
	}
}

int32 ABBArenaGenerator::AddInstance(UStaticMesh* Mesh, const FVector& Loc, float Yaw, float Scale, bool bCollide, float CullDistance, int32 CustomFloats)
{
	if (!Mesh) return INDEX_NONE;
	TObjectPtr<UHierarchicalInstancedStaticMeshComponent>& H = Instancers.FindOrAdd(Mesh);
	if (!H)
	{
		H = NewObject<UHierarchicalInstancedStaticMeshComponent>(this);
		H->SetStaticMesh(Mesh);
		H->SetupAttachment(RootComponent);
		H->SetCollisionProfileName(bCollide ? TEXT("BlockAll") : TEXT("NoCollision"));
		H->SetMobility(EComponentMobility::Static);
		if (!bCollide) H->SetCastShadow(false);
		if (CullDistance > 0.f) H->SetCullDistances(int32(CullDistance * 0.8f), int32(CullDistance));
		H->NumCustomDataFloats = CustomFloats;
		H->RegisterComponent();
	}
	const int32 Index = H->AddInstance(FTransform(FRotator(0.f, Yaw, 0.f), GetActorLocation() + Loc, FVector(Scale)), true);
	++InstanceCount;
	LayoutHash += int64(HashCombine(GetTypeHash(Mesh->GetFName()), GetTypeHash(FIntVector(FMath::RoundToInt(Loc.X / 10.f), FMath::RoundToInt(Loc.Y / 10.f), FMath::RoundToInt(Yaw)))));
	return Index;
}

void ABBArenaGenerator::BuildDeadMiddle(FRandomStream& R)
{
	auto Ground = [&](const FVector2D& P) { return FVector(P.X, P.Y, GetHeightAt(P.X, P.Y)); };

	// Paved plaza: the Dead Middle reads as a built place, not a clearing.
	AddInstance(Plaza, Ground(FVector2D::ZeroVector) - FVector(0, 0, 2.f), R.FRandRange(0.f, 360.f), 1.f);
	// Centre landmark: the Heart Tree (~70 m, climbable; its canopy shades the whole plinth ring).
	const float CentreYaw = R.FRandRange(0.f, 360.f);
	AddInstance(CentreLandmark(), Ground(FVector2D::ZeroVector), CentreYaw, 1.f);
	// Its hanging lanterns glow: one small warm light per "Lantern" socket (no shadows: cheap enough for Quest).
	if (UStaticMesh* Centre = CentreLandmark())
	{
		const FTransform TreeXf(FRotator(0.f, CentreYaw, 0.f), GetActorLocation() + Ground(FVector2D::ZeroVector));
		for (const UStaticMeshSocket* Sock : Centre->Sockets)
		{
			if (!Sock || !Sock->SocketName.ToString().Contains(TEXT("Lantern"))) continue;
			UPointLightComponent* L = NewObject<UPointLightComponent>(this);
			L->SetupAttachment(RootComponent);
			L->SetMobility(EComponentMobility::Movable);
			L->SetCastShadows(false);
			L->SetIntensityUnits(ELightUnits::Candelas);
			L->SetIntensity(LanternIntensity);
			L->SetAttenuationRadius(LanternRadius);
			L->SetLightColor(FLinearColor(1.f, 0.62f, 0.28f));
			L->RegisterComponent();
			L->SetWorldLocation(TreeXf.TransformPosition(Sock->RelativeLocation));
			LanternLights.Add(L);
		}
	}

	// One start plinth per player, facing the centre.
	const float RingRot = R.FRandRange(0.f, 2.f * PI);
	for (int32 i = 0; i < PlayerCount; ++i)
	{
		const float A = RingRot + 2.f * PI * i / PlayerCount;
		const FVector2D P = FVector2D(FMath::Cos(A), FMath::Sin(A)) * PlinthRingRadius;
		const FVector G = Ground(P);
		const float FacingYaw = FMath::RadiansToDegrees(A) + 180.f;
		AddInstance(Plinth, G + FVector(0, 0, 14.f), FacingYaw, 1.f); // stands on the paving
		SpawnPoints.Add(FTransform(FRotator(0, FacingYaw, 0), GetActorLocation() + G + FVector(0, 0, 56.f)));
	}

	// Supply spots between the Heart Tree's roots (out to ~16 m) and the plinths (22 m): the reason to risk the bloodbath.
	// No crate meshes (removed on request): loot will lie on the paving at these spots.
	const int32 Crates = R.RandRange(14, 22);
	TArray<FVector2D> CratePts;
	for (int32 i = 0, Tries = 0; i < Crates && Tries < 400; ++Tries)
	{
		const float A = R.FRandRange(0.f, 2.f * PI), Rad = HeartTree ? R.FRandRange(1650.f, 1950.f) : R.FRandRange(450.f, 1500.f);
		const FVector2D P = FVector2D(FMath::Cos(A), FMath::Sin(A)) * Rad;
		bool bFree = true;
		for (const FVector2D& O : CratePts) bFree &= FVector2D::DistSquared(O, P) > FMath::Square(110.f);
		if (!bFree) continue;
		CratePts.Add(P);
		const FVector G = Ground(P);
		(void)R.FRandRange(0.f, 90.f);   // (was the crate's yaw; random draws kept so the rest of the layout stays the same)
		FBBLootSpot S; S.Location = GetActorLocation() + G + FVector(0, 0, 20.f); S.Tier = R.FRand() < 0.6f ? EBBLootTier::Rare : EBBLootTier::Uncommon; S.bInDeadMiddle = true;
		if (R.FRand() < 0.3f) { (void)R.FRandRange(-20.f, 20.f); }   // (was a stacked second crate)
		LootSpots.Add(S);
		++i;
	}

	// Route angles (where routes enter the Dead Middle) become gates.
	TArray<float> GateAngles;
	for (const FPolyline& P : Routes) GateAngles.Add(FMath::Atan2(P.Points[0].Y, P.Points[0].X));
	auto NearGate = [&](float A, float Tol)
	{
		for (float G : GateAngles) if (FMath::Abs(FMath::FindDeltaAngleRadians(A, G)) < Tol) return true;
		return false;
	};

	// Gates: an arch over most route entrances.
	for (float G : GateAngles)
	{
		if (R.FRand() < 0.65f)
		{
			const FVector2D P = FVector2D(FMath::Cos(G), FMath::Sin(G)) * DeadMiddleRadius * 0.95f;
			AddInstance(Arch, Ground(P), FMath::RadiansToDegrees(G) - 90.f, 1.15f); // opening faces along the route
		}
	}

	// (Was: cover wall fragments on the paving between the plinth ring and the gates.)
	const int32 Walls = R.RandRange(3, 6);
	for (int32 i = 0, Tries = 0; i < Walls && Tries < 60; ++Tries)
	{
		const float A = R.FRandRange(0.f, 2.f * PI);
		if (NearGate(A, 0.3f)) continue;
		const FVector2D P = FVector2D(FMath::Cos(A), FMath::Sin(A)) * R.FRandRange(2800.f, 3400.f);
		// No wall blocks on the paving (removed on request): random draws kept so the rest of the layout stays the same.
		(void)P; (void)Pick(R, RuinWalls); (void)R.FRandRange(-25.f, 25.f);
		++i;
	}
}

void ABBArenaGenerator::BuildRuins(FRandomStream& R)
{
	const int32 Want = R.RandRange(2, 4);
	TArray<FVector2D> Sites;
	for (int32 Tries = 0; Sites.Num() < Want && Tries < 300; ++Tries)
	{
		const float A = R.FRandRange(0.f, 2.f * PI), Rad = R.FRandRange(0.3f, 0.66f) * HalfSize;
		const FVector2D C = FVector2D(FMath::Cos(A), FMath::Sin(A)) * Rad;
		if (DistToRoutes(C) < 1500.f) continue;
		if (River.Points.Num() && DistToPolyline(River, C) < 2200.f) continue;
		if (GetHeightAt(C.X, C.Y) < WaterLevel + 150.f) continue;
		if (IsReserved(C, 1600.f)) continue;
		bool bFar = true;
		for (const FVector2D& S : Sites) bFar &= FVector2D::DistSquared(S, C) > FMath::Square(9000.f);
		if (!bFar) continue;
		Sites.Add(C);
	}

	for (const FVector2D& C : Sites)
	{
		const float Yaw = R.FRandRange(0.f, 360.f);
		const FVector2D Ax(FMath::Cos(FMath::DegreesToRadians(Yaw)), FMath::Sin(FMath::DegreesToRadians(Yaw)));
		const FVector2D Ay(-Ax.Y, Ax.X);
		auto At = [&](float U, float W) { const FVector2D P = C + Ax * U + Ay * W; return FVector(P.X, P.Y, GetHeightAt(P.X, P.Y)); };

		// Remains of a rectangular building: some walls standing, some gone.
		const FVector2D Sides[4][2] = { {{0, -450}, {0, 0}}, {{0, 450}, {0, 0}}, {{-600, 0}, {90, 0}}, {{600, 0}, {90, 0}} };
		for (int32 s = 0; s < 4; ++s)
		{
			if (R.FRand() < 0.35f) continue;
			AddInstance(Pick(R, RuinWalls), At(Sides[s][0].X, Sides[s][0].Y), Yaw + Sides[s][1].X + R.FRandRange(-6.f, 6.f), 1.f);
		}
		if (R.FRand() < 0.5f) AddInstance(Arch, At(R.FRandRange(-1100.f, 1100.f), 900.f), Yaw, 1.f);

		for (int32 k = 0; k < R.RandRange(2, 3); ++k)
		{
			const FVector G = At(R.FRandRange(-350.f, 350.f), R.FRandRange(-250.f, 250.f));
			AddInstance(Crate, G, R.FRandRange(0.f, 90.f), 1.f);
			FBBLootSpot S; S.Location = GetActorLocation() + G + FVector(0, 0, 85.f);
			S.Tier = R.FRand() < 0.3f ? EBBLootTier::Rare : EBBLootTier::Uncommon;
			LootSpots.Add(S);
		}
		Reserved.Add(FVector4(C.X, C.Y, 1600.f, 0));
		++RuinSites;
	}
}

float ABBArenaGenerator::ForestDensity(const FVector2D& P) const
{
	// Groves and clearings instead of an even spread.
	float D = FMath::SmoothStep(-0.05f, 0.4f, FMath::PerlinNoise2D(P / 7000.f + NoiseOffset * 0.9f));
	D = FMath::Max(D, 0.6f * FMath::SmoothStep(0.2f, 0.6f, FMath::PerlinNoise2D(P / 2500.f + NoiseOffset * 1.3f)));
	switch (GetBiomeAt(P.X, P.Y))
	{
	case EBBBiome::Forest:        break;
	case EBBBiome::DarkWoods:     D = FMath::Min(1.f, D * 1.15f + 0.1f); break;
	case EBBBiome::RockyHighland: D *= 0.35f; break;
	case EBBBiome::Meadow:        D *= 0.12f; break;
	}
	// Tree lines walk beside the roads (never on them).
	const float DR = DistToRoutes(P);
	if (DR > 1100.f && DR < 2300.f && GetBiomeAt(P.X, P.Y) != EBBBiome::Meadow) D = FMath::Max(D, 0.55f);
	return D;
}

void ABBArenaGenerator::BuildVillages(FRandomStream& R)
{
	for (FBBDistrictSite& D : Districts)
	{
		const FVector2D C(D.Centre);
		const FVector2D In = (-C).GetSafeNormal();             // direction of the road to the Dead Middle
		const float InAng = FMath::Atan2(In.Y, In.X);
		auto At = [&](const FVector2D& P) { return FVector(P.X, P.Y, GetHeightAt(P.X, P.Y)); };
		D.Centre = At(C);

		// Square: well in the middle, lanterns around it, two district banners where the road arrives.
		AddInstance(Well, At(C), R.FRandRange(0.f, 360.f), 1.f);
		for (int32 k = 0; k < 4; ++k)
		{
			const float A = InAng + PI / 4 + k * HALF_PI + R.FRandRange(-0.2f, 0.2f);
			AddInstance(LanternPost, At(C + FVector2D(FMath::Cos(A), FMath::Sin(A)) * 650.f), FMath::RadiansToDegrees(A), 1.f);
		}
		const FVector2D Perp(-In.Y, In.X);
		for (int32 side = -1; side <= 1; side += 2)
		{
			const FVector2D B = C + In * 1050.f + Perp * (side * 260.f);
			const int32 Idx = AddInstance(BannerPole, At(B), FMath::RadiansToDegrees(InAng) + 90.f, 1.f, true, 0.f, 3);
			if (Idx != INDEX_NONE)
			{
				if (UHierarchicalInstancedStaticMeshComponent* H = Instancers.FindRef(BannerPole))
				{
					H->SetCustomData(Idx, { D.Colour.R, D.Colour.G, D.Colour.B }, true);
				}
			}
		}

		// Houses around the square, doors facing it, leaving the road entrance open.
		const int32 N = R.RandRange(4, 6);
		const float Gap = 0.9f; // radians kept clear around the road
		for (int32 h = 0; h < N; ++h)
		{
			const float A = InAng + Gap / 2 + (2.f * PI - Gap) * (h + 0.5f) / N + R.FRandRange(-0.12f, 0.12f);
			const FVector2D HP = C + FVector2D(FMath::Cos(A), FMath::Sin(A)) * R.FRandRange(1350.f, 1750.f);
			const FVector2D ToSquare = (C - HP).GetSafeNormal();
			const float Yaw = FMath::RadiansToDegrees(FMath::Atan2(ToSquare.Y, ToSquare.X)) - 90.f; // mesh front is +Y
			FVector G = At(HP);
			G.Z = FMath::Min(G.Z, FMath::Min(GetHeightAt(HP.X + 300.f, HP.Y), GetHeightAt(HP.X - 300.f, HP.Y))); // footing never floats
			AddInstance(Pick(R, Houses), G - FVector(0, 0, 20.f), Yaw + R.FRandRange(-4.f, 4.f), 1.f);
			++HouseCount;
			FBBLootSpot L; L.Location = GetActorLocation() + G + FVector(0, 0, 70.f);
			L.Tier = R.FRand() < 0.25f ? EBBLootTier::Uncommon : EBBLootTier::Common;
			LootSpots.Add(L);

			// A short run of fence to the next house on some sides.
			if (R.FRand() < 0.5f)
			{
				const float FA = A + (PI / N) * 0.9f;
				for (int32 f = 0; f < 3; ++f)
				{
					const float SA = FA + f * 0.13f;
					if (FMath::Abs(FMath::FindDeltaAngleRadians(SA, InAng)) < Gap * 0.5f + 0.2f) continue; // keep the road open
					const FVector2D FP = C + FVector2D(FMath::Cos(SA), FMath::Sin(SA)) * 2150.f;
					AddInstance(Fence, At(FP), FMath::RadiansToDegrees(SA) + 90.f, 1.f);
				}
			}
		}
	}
}

void ABBArenaGenerator::Scatter(FRandomStream& R)
{
	auto Slope = [&](float X, float Y)
	{
		const float D = 150.f;
		const FVector Nrm = FVector(GetHeightAt(X - D, Y) - GetHeightAt(X + D, Y), GetHeightAt(X, Y - D) - GetHeightAt(X, Y + D), 2.f * D).GetSafeNormal();
		return 1.f - Nrm.Z;
	};
	auto NearVillageSquare = [&](const FVector2D& P, float Rad)
	{
		for (const FBBDistrictSite& D : Districts) if (FVector2D::DistSquared(P, FVector2D(D.Centre)) < Rad * Rad) return true;
		return false;
	};

	// --- Woodland pass: trees, undergrowth, deadwood (700 cm cells).
	const float Cell = 700.f;
	const int32 N = FMath::CeilToInt(HalfSize * 2.f / Cell);
	for (int32 gy = 0; gy < N; ++gy)
	{
		for (int32 gx = 0; gx < N; ++gx)
		{
			const FVector2D P(-HalfSize + (gx + R.FRand()) * Cell, -HalfSize + (gy + R.FRand()) * Cell);
			const float U = R.FRand(), Yaw = R.FRandRange(0.f, 360.f), Sc = R.FRandRange(0.85f, 1.15f);
			const float Rad = P.Size();
			if (Rad < DeadMiddleRadius * 1.25f || Rad > HalfSize * 0.95f) continue;
			const float Z = GetHeightAt(P.X, P.Y);
			if (Z < WaterLevel + 40.f) continue;
			const float DR = DistToRoutes(P);
			const float S = Slope(P.X, P.Y);
			const FVector G(P.X, P.Y, Z);
			const EBBBiome Biome = GetBiomeAt(P.X, P.Y);
			const float Dens = Rad > HalfSize * 0.78f ? 0.15f : ForestDensity(P);

			const float TreeChance = 0.02f + 0.24f * Dens;
			if (U < TreeChance)
			{
				UStaticMesh* M = (Biome == EBBBiome::DarkWoods || Biome == EBBBiome::RockyHighland) ? Pick(R, DarkTrees) : Pick(R, GreenTrees);
				bool bOk = M && DR > 1000.f && S < 0.4f && !IsReserved(P, 900.f);
				for (int32 t = 0; bOk && t < TreePoints.Num(); ++t) bOk = FVector2D::DistSquared(TreePoints[t], P) >= FMath::Square(TreeSpacing);
				if (bOk)
				{
					TreePoints.Add(P);
					// Old giants deep in the groves, younger trees at the edges.
					AddInstance(M, G - FVector(0, 0, 80.f), Yaw, FMath::Lerp(0.75f, 1.25f, Dens) * R.FRandRange(0.92f, 1.08f));
				}
				continue;
			}
			if (DR < PathClearance || IsReserved(P, 200.f)) continue;
			const float V = (U - TreeChance) / (1.f - TreeChance);
			if (V < 0.05f + 0.15f * Dens) AddInstance(Pick(R, Bushes), G - FVector(0, 0, 10.f), Yaw, Sc, false, 15000.f);
			else if (V < 0.06f + 0.19f * Dens && Dens > 0.4f) AddInstance(R.FRand() < 0.5f ? Log : Stump, G - FVector(0, 0, 5.f), Yaw, Sc, true, 20000.f);

			// Exploration loot: a few common spots spread through the outer areas.
			if (R.FRand() < 0.01f && Rad > DeadMiddleRadius * 1.6f)
			{
				FBBLootSpot L; L.Location = GetActorLocation() + G + FVector(0, 0, 20.f); L.Tier = EBBLootTier::Common;
				LootSpots.Add(L);
			}
		}
	}

	// --- Grass pass: dense clumps (interactive grass), thickest in clearings and meadows.
	const float GCell = 320.f;
	const int32 GN = FMath::CeilToInt(HalfSize * 2.f / GCell);
	for (int32 gy = 0; gy < GN; ++gy)
	{
		for (int32 gx = 0; gx < GN; ++gx)
		{
			const FVector2D P(-HalfSize + (gx + R.FRand()) * GCell, -HalfSize + (gy + R.FRand()) * GCell);
			const float U = R.FRand(), Yaw = R.FRandRange(0.f, 360.f), Sc = R.FRandRange(0.8f, 1.25f);
			const float Rad = P.Size();
			if (Rad < DeadMiddleRadius * 1.12f || Rad > HalfSize * 0.8f) continue;
			const float Z = GetHeightAt(P.X, P.Y);
			if (Z < WaterLevel + 25.f || Slope(P.X, P.Y) > 0.45f) continue;
			if (DistToRoutes(P) < 190.f || NearVillageSquare(P, 800.f)) continue;
			const float Dens = ForestDensity(P);
			const bool bMeadow = GetBiomeAt(P.X, P.Y) == EBBBiome::Meadow;
			const float Chance = (bMeadow ? 0.8f : 0.62f) - 0.4f * Dens;
			if (U > Chance) continue;
			const float W = U / Chance;
			UStaticMesh* M = W < 0.18f && (bMeadow || Dens < 0.3f) ? GrassFlowers : (W < 0.45f ? GrassTall : Grass);
			AddInstance(M, FVector(P.X, P.Y, Z - 3.f), Yaw, Sc, false, 7000.f);
		}
	}
}

FBBArenaReport ABBArenaGenerator::Validate()
{
	FBBArenaReport Rep;
	Rep.Seed = Seed;
	Rep.Instances = InstanceCount;
	Rep.RuinSites = RuinSites;
	Rep.Villages = Districts.Num();
	Rep.Houses = HouseCount;
	Rep.LootSpots = LootSpots.Num();
	Rep.LayoutHash = LayoutHash;
	Rep.Paths = Routes.Num();
	for (const FBBLootSpot& L : LootSpots) Rep.LootInDeadMiddle += L.bInDeadMiddle ? 1 : 0;

	const TObjectPtr<UHierarchicalInstancedStaticMeshComponent>* Mono = Instancers.Find(CentreLandmark());
	Rep.bHasDeadMiddle = Mono && *Mono && (*Mono)->GetInstanceCount() == 1 && SpawnPoints.Num() == PlayerCount;
	Rep.SpawnPoints = SpawnPoints.Num();

	UWorld* W = GetWorld();
	if (!W) return Rep;
	FCollisionQueryParams Q(SCENE_QUERY_STAT(BBArenaValidate), false);
	const FCollisionShape Body = FCollisionShape::MakeCapsule(30.f, 80.f);
	for (const FTransform& T : SpawnPoints)
	{
		const FVector L = T.GetLocation();
		FHitResult Down;
		const bool bGround = W->LineTraceSingleByChannel(Down, L + FVector(0, 0, 30.f), L - FVector(0, 0, 100.f), ECC_Visibility, Q);
		const bool bBlocked = W->OverlapAnyTestByChannel(L + FVector(0, 0, 100.f), FQuat::Identity, ECC_Pawn, Body, Q);
		if (!bGround || bBlocked) ++Rep.BlockedSpawns;
	}

	// Routes must be walkable from the Dead Middle to the outer arena.
	FCollisionQueryParams PQ(SCENE_QUERY_STAT(BBArenaPaths), false);
	PQ.AddIgnoredComponent(Terrain.Get());
	const FCollisionShape Walker = FCollisionShape::MakeCapsule(45.f, 60.f);
	for (const FPolyline& P : Routes)
	{
		for (int32 i = 0; i + 1 < P.Points.Num(); ++i)
		{
			const float Len = FVector2D::Distance(P.Points[i], P.Points[i + 1]);
			for (float d = 0.f; d < Len; d += 400.f)
			{
				const FVector2D Q2 = FMath::Lerp(P.Points[i], P.Points[i + 1], d / Len);
				if (Q2.Size() < DeadMiddleRadius * 1.0f) continue; // inside the gate (arch legs straddle it)
				const FVector At = GetActorLocation() + FVector(Q2.X, Q2.Y, GetHeightAt(Q2.X, Q2.Y) + 140.f);
				if (W->OverlapAnyTestByChannel(At, FQuat::Identity, ECC_Pawn, Walker, PQ)) ++Rep.BlockedPathSamples;
			}
		}
	}
	UE_LOG(LogBBArena, Log, TEXT("Arena report: %s"), *Rep.ToString());
	return Rep;
}
