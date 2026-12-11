#include "BBSeveredLimb.h"
#include "BBGoreManager.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"

ABBSeveredLimb::ABBSeveredLimb()
{
	PrimaryActorTick.bCanEverTick = true;
	bReplicates = false;
	InitialLifeSpan = 120.f;
}

void ABBSeveredLimb::AddPiece(UStaticMesh* Mesh, const FTransform& WorldTransform, UMaterialInterface* Material0, UMaterialInterface* Material1)
{
	if (!Mesh) return;
	UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this);
	C->SetStaticMesh(Mesh);
	if (Material0) C->SetMaterial(0, Material0);
	if (Material1 && C->GetNumMaterials() > 1) C->SetMaterial(1, Material1);
	C->SetMobility(EComponentMobility::Movable);
	C->SetCollisionProfileName(TEXT("PhysicsActor"));
	C->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
	C->SetLinearDamping(0.35f);
	C->SetAngularDamping(2.5f);
	C->BodyInstance.bUseCCD = true;
	C->SetWorldTransform(WorldTransform);
	if (!RootPiece)
	{
		RootPiece = C;
		SetRootComponent(C);
		C->SetWorldTransform(WorldTransform);
		CutLocal = FVector::ZeroVector; // pieces pivot on their joint = the cut
	}
	else
	{
		C->AttachToComponent(RootPiece, FAttachmentTransformRules(EAttachmentRule::KeepWorld, true));
	}
	C->RegisterComponent();
}

void ABBSeveredLimb::AddCap(UStaticMesh* CapMesh, const FVector& Location, const FVector& OutDir, float Scale)
{
	if (!RootPiece) return;
	CutDirLocal = RootPiece->GetComponentTransform().InverseTransformVectorNoScale(OutDir);
	CutLocal = RootPiece->GetComponentTransform().InverseTransformPosition(Location);
	if (!CapMesh) return;
	UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this);
	C->SetStaticMesh(CapMesh);
	C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	C->SetMobility(EComponentMobility::Movable);
	C->SetWorldTransform(FTransform(FRotationMatrix::MakeFromZ(OutDir).ToQuat(), Location, FVector(Scale)));
	C->AttachToComponent(RootPiece, FAttachmentTransformRules::KeepWorldTransform);
	C->RegisterComponent();
	CutDirLocal = RootPiece->GetComponentTransform().InverseTransformVectorNoScale(OutDir);
	CutLocal = RootPiece->GetComponentTransform().InverseTransformPosition(Location);
}

void ABBSeveredLimb::Launch(const FVector& Velocity, const FVector& AngularDegPerSec)
{
	if (!RootPiece) return;
	RootPiece->SetSimulatePhysics(true);
	RootPiece->SetPhysicsLinearVelocity(Velocity);
	RootPiece->SetPhysicsAngularVelocityInDegrees(AngularDegPerSec);
}

void ABBSeveredLimb::HoldIn(USceneComponent* Hand, FName Socket)
{
	if (!RootPiece || !Hand) return;
	RootPiece->SetSimulatePhysics(false);
	RootPiece->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	RootPiece->AttachToComponent(Hand, FAttachmentTransformRules::KeepWorldTransform, Socket);
}

void ABBSeveredLimb::Release(FVector Velocity)
{
	if (!RootPiece) return;
	RootPiece->DetachFromComponent(FDetachmentTransformRules::KeepWorldTransform);
	RootPiece->SetCollisionProfileName(TEXT("PhysicsActor"));
	RootPiece->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
	Launch(Velocity, FVector(FMath::FRandRange(-300.f, 300.f), FMath::FRandRange(-300.f, 300.f), FMath::FRandRange(-300.f, 300.f)));
}

void ABBSeveredLimb::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Age += DeltaSeconds;
	if (!RootPiece || Age > BleedSeconds) return;
	// Drips from the cut end, fading out.
	const float Rate = 14.f * FMath::Square(1.f - Age / BleedSeconds);
	DripAccum += Rate * DeltaSeconds;
	if (DripAccum >= 1.f)
	{
		const int32 N = FMath::FloorToInt(DripAccum);
		DripAccum -= N;
		const FTransform& T = RootPiece->GetComponentTransform();
		if (ABBGoreManager* G = ABBGoreManager::Get(GetWorld()))
		{
			G->Spray(T.TransformPosition(CutLocal), T.TransformVectorNoScale(CutDirLocal) + FVector(0, 0, -0.5f), 60.f, N, 40.f, 1.2f);
		}
	}
}
