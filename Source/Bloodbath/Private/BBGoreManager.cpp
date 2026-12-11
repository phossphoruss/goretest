#include "BBGoreManager.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Materials/MaterialInterface.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	const FTransform Hidden(FQuat::Identity, FVector(0, 0, -1e6), FVector(0.0001f));

	UInstancedStaticMeshComponent* MakeISM(AActor* Owner, FName Name, const TCHAR* MeshPath, bool bShadow)
	{
		UInstancedStaticMeshComponent* C = Owner->CreateDefaultSubobject<UInstancedStaticMeshComponent>(Name);
		ConstructorHelpers::FObjectFinder<UStaticMesh> M(MeshPath);
		if (M.Succeeded()) C->SetStaticMesh(M.Object);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->SetCastShadow(bShadow);
		C->SetMobility(EComponentMobility::Movable);
		C->SetCanEverAffectNavigation(false);
		return C;
	}
}

ABBGoreManager::ABBGoreManager()
{
	PrimaryActorTick.bCanEverTick = true;
	bReplicates = false;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent = Root;
	DropMesh = MakeISM(this, TEXT("Drops"), TEXT("/Game/Bloodbath/Gore/SM_BloodDrop.SM_BloodDrop"), false);
	SplatMeshA = MakeISM(this, TEXT("SplatsA"), TEXT("/Game/Bloodbath/Gore/SM_BloodSplat_A.SM_BloodSplat_A"), false);
	SplatMeshB = MakeISM(this, TEXT("SplatsB"), TEXT("/Game/Bloodbath/Gore/SM_BloodSplat_B.SM_BloodSplat_B"), false);
	PoolMesh = MakeISM(this, TEXT("Pools"), TEXT("/Game/Bloodbath/Gore/SM_BloodPool.SM_BloodPool"), false);
	for (UInstancedStaticMeshComponent* C : { DropMesh.Get(), SplatMeshA.Get(), SplatMeshB.Get(), PoolMesh.Get() }) C->SetupAttachment(Root);
	Rng.Initialize(0x600D);
}

ABBGoreManager* ABBGoreManager::Get(UWorld* World)
{
	if (!World) return nullptr;
	TActorIterator<ABBGoreManager> It(World);
	if (It) return *It;
	FActorSpawnParameters P;
	P.ObjectFlags |= RF_Transient;  // never saved into a level
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	return World->SpawnActor<ABBGoreManager>(FVector::ZeroVector, FRotator::ZeroRotator, P);
}

void ABBGoreManager::EnsureInstances()
{
	// Fixed pools of instances: drops/splats reuse slots so nothing is ever added or removed mid-fight.
	if (DropInstances == 0)
	{
		TArray<FTransform> T; T.Init(Hidden, MaxDrops);
		DropMesh->AddInstances(T, false, true);
		T.Init(Hidden, MaxSplats / 2);
		SplatMeshA->AddInstances(T, false, true);
		SplatMeshB->AddInstances(T, false, true);
		T.Init(Hidden, MaxPools);
		PoolMesh->AddInstances(T, false, true);
		DropInstances = MaxDrops;
	}
}

void ABBGoreManager::Spray(FVector Origin, FVector Direction, float Speed, int32 Count, float ConeDegrees, float DropSize)
{
	const FVector Dir = Direction.GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
	const float Cone = FMath::DegreesToRadians(FMath::Clamp(ConeDegrees, 0.f, 89.f));
	for (int32 i = 0; i < Count; ++i)
	{
		if (Drops.Num() >= MaxDrops) Drops.RemoveAt(0, 1, EAllowShrinking::No); // oldest goes first
		FDrop D;
		D.Pos = Origin + Rng.VRand() * 1.5f;
		D.Vel = Rng.VRandCone(Dir, Cone) * Speed * Rng.FRandRange(0.55f, 1.15f);
		D.Size = DropSize * Rng.FRandRange(0.6f, 1.6f);
		D.Age = 0.f;
		Drops.Add(D);
	}
}

FTransform ABBGoreManager::SurfaceTransform(const FVector& Location, const FVector& Normal, float Radius, float Lift) const
{
	const FVector N = Normal.GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
	const FQuat Base = FRotationMatrix::MakeFromZ(N).ToQuat();
	const FQuat Spin(N, FMath::FRandRange(0.f, 2.f * PI));
	const float S = Radius / 45.f; // meshes are ~90 cm across
	return FTransform(Spin * Base, Location + N * Lift, FVector(S, S * FMath::FRandRange(0.8f, 1.2f), 1.f));
}

void ABBGoreManager::AddSplat(FVector Location, FVector Normal, float Radius)
{
	EnsureInstances();
	const int32 Half = MaxSplats / 2;
	const int32 Slot = NextSplat++ % MaxSplats;
	UInstancedStaticMeshComponent* C = Slot < Half ? SplatMeshA : SplatMeshB;
	const float Lift = 0.25f + (SplatsMade % 9) * 0.04f; // stacked splats never z-fight
	C->UpdateInstanceTransform(Slot % Half, SurfaceTransform(Location, Normal, Radius, Lift), true, true, true);
	++SplatsMade;
}

void ABBGoreManager::AddStuckSplat(UPrimitiveComponent* On, FName Bone, const FVector& Location, const FVector& Normal, float Radius)
{
	if (!On || !SplatMeshA || !SplatMeshA->GetStaticMesh()) return;
	UStaticMeshComponent* C = nullptr;
	if (StuckSplats.Num() < MaxStuckSplats)
	{
		C = NewObject<UStaticMeshComponent>(this);
		C->SetStaticMesh(SplatMeshA->GetStaticMesh());
		if (UMaterialInterface* M = SplatMeshA->GetMaterial(0)) C->SetMaterial(0, M);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->SetCastShadow(false);
		C->SetMobility(EComponentMobility::Movable);
		C->SetCanEverAffectNavigation(false);
		C->RegisterComponent();
		StuckSplats.Add(C);
	}
	else
	{
		C = StuckSplats[NextStuck++ % StuckSplats.Num()];
		if (!C) return;
		C->DetachFromComponent(FDetachmentTransformRules::KeepWorldTransform);
	}
	C->SetWorldTransform(SurfaceTransform(Location, Normal, Radius, 0.15f));
	C->AttachToComponent(On, FAttachmentTransformRules::KeepWorldTransform, Bone);
	C->SetVisibility(true);
	++SplatsMade;
}

void ABBGoreManager::AddPool(FVector Location, FVector Normal, float Radius, float GrowSeconds)
{
	EnsureInstances();
	FPool P;
	P.Instance = NextPool++ % MaxPools;
	P.Base = SurfaceTransform(Location, Normal, 1.f, 0.2f);
	P.Radius = Radius;
	P.Grow = FMath::Max(GrowSeconds, 0.1f);
	P.Age = 0.f;
	Pools.RemoveAll([&](const FPool& Q) { return Q.Instance == P.Instance; });
	Pools.Add(P);
}

void ABBGoreManager::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const float Dt = FMath::Min(DeltaSeconds, 1.f / 20.f);
	if (Drops.Num() == 0 && Pools.Num() == 0) return;
	EnsureInstances();

	FCollisionObjectQueryParams Obj;
	Obj.AddObjectTypesToQuery(ECC_WorldStatic);
	Obj.AddObjectTypesToQuery(ECC_WorldDynamic);
	Obj.AddObjectTypesToQuery(ECC_PhysicsBody);
	FCollisionQueryParams Q(SCENE_QUERY_STAT(BBBloodDrop), false);

	TArray<FTransform> Xf;
	Xf.Reserve(MaxDrops);
	for (int32 i = 0; i < Drops.Num();)
	{
		FDrop& D = Drops[i];
		D.Age += Dt;
		D.Vel.Z -= Gravity * Dt;
		D.Vel *= 1.f - 0.25f * Dt; // a little air drag
		const FVector Next = D.Pos + D.Vel * Dt;
		FHitResult Hit;
		if (GetWorld()->LineTraceSingleByObjectType(Hit, D.Pos, Next, Obj, Q))
		{
			if (Rng.FRand() < SplatChance)
			{
				const float Radius = 2.5f + D.Size * Rng.FRandRange(1.5f, 4.f);
				UPrimitiveComponent* HitC = Hit.GetComponent();
				// World splats are fixed in place: on a moving thing (a severed limb flying off, a body) they would
				// stay hanging where it was and pile up in mid-air. Glue those to the thing instead.
				if (HitC && HitC->Mobility == EComponentMobility::Movable) AddStuckSplat(HitC, Hit.BoneName, Hit.ImpactPoint, Hit.ImpactNormal, Radius * 0.6f);
				else AddSplat(Hit.ImpactPoint, Hit.ImpactNormal, Radius);
			}
			Drops.RemoveAtSwap(i, 1, EAllowShrinking::No);
			continue;
		}
		D.Pos = Next;
		if (D.Age > 4.f) { Drops.RemoveAtSwap(i, 1, EAllowShrinking::No); continue; }
		const float Speed = D.Vel.Size();
		const FQuat Rot = Speed > 1.f ? FRotationMatrix::MakeFromX(D.Vel / Speed).ToQuat() : FQuat::Identity;
		const float S = D.Size * DropScale;
		Xf.Add(FTransform(Rot, D.Pos, FVector(S * (1.f + Speed / 250.f), S, S)));
		++i;
	}
	while (Xf.Num() < DropInstances) Xf.Add(Hidden);
	DropMesh->BatchUpdateInstancesTransforms(0, Xf, true, true, true);

	for (int32 i = 0; i < Pools.Num();)
	{
		FPool& P = Pools[i];
		P.Age += Dt;
		const float A = FMath::Clamp(P.Age / P.Grow, 0.f, 1.f);
		const float R = P.Radius * (1.f - FMath::Square(1.f - A)) + 1.f; // fast at first, then slows
		FTransform T = P.Base;
		T.SetScale3D(FVector(R / 45.f, R / 45.f * 0.9f, 1.f));
		PoolMesh->UpdateInstanceTransform(P.Instance, T, true, true, true);
		if (A >= 1.f) Pools.RemoveAtSwap(i, 1, EAllowShrinking::No); else ++i;
	}
}
