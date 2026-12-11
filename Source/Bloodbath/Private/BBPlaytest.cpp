#include "BBPlaytest.h"
#include "BBGoreTest.h"
#include "BBPuppet.h"
#include "BBVRPawn.h"
#include "Components/StaticMeshComponent.h"
#include "Components/SphereComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "UObject/ConstructorHelpers.h"
#include "GameFramework/PlayerController.h"

ABBPlaytestKit::ABBPlaytestKit()
{
	PrimaryActorTick.bCanEverTick = true;
	USceneComponent* Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent = Root;
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cyl(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	auto Make = [&](const TCHAR* Name, FVector Loc, FVector Scale)
	{
		UStaticMeshComponent* C = CreateDefaultSubobject<UStaticMeshComponent>(Name);
		C->SetupAttachment(Root);
		if (Cyl.Succeeded()) C->SetStaticMesh(Cyl.Object);
		C->SetRelativeLocation(Loc);
		C->SetRelativeScale3D(Scale);
		C->SetCollisionProfileName(TEXT("BlockAll"));
		return C;
	};
	Pedestal = Make(TEXT("Pedestal"), FVector(0, 0, 50), FVector(0.45f, 0.45f, 1.0f));      // 1 m tall
	Button = Make(TEXT("Button"), FVector(0, 0, 103), FVector(0.22f, 0.22f, 0.06f));
	Button->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Stand = Make(TEXT("SwordStand"), FVector(0, 120, 45), FVector(0.3f, 0.3f, 0.9f));
}

void ABBPlaytestKit::BeginPlay()
{
	Super::BeginPlay();
	SwordHome = GetActorLocation() + FVector(0, 120, 100);   // blade stands on the post (grip at the bottom)
	FActorSpawnParameters P;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	Sword = GetWorld()->SpawnActor<ABBGoreTestBlade>(SwordHome, FRotator::ZeroRotator, P);
	if (Sword.IsValid()) Sword->SwingSpeedScale = 1.f;   // real arm speed, not a mouse drag
}

void ABBPlaytestKit::Summon(const FVector& Near, const FVector& Toward)
{
	FVector Dir = (Toward - Near).GetSafeNormal2D();
	if (Dir.IsNearlyZero()) Dir = FVector::ForwardVector;
	FActorSpawnParameters P;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	const FVector At = GetActorLocation() + Dir * 260.f;
	ABBPuppet* D = GetWorld()->SpawnActor<ABBPuppet>(At, (-Dir).Rotation(), P);
	if (!D) return;
	D->SetActorRotation(FRotator(0.f, (-Dir).Rotation().Yaw + 90.f, 0.f));   // faces the player (mesh forward is +Y)
	Dummies.Add(D);
	while (Dummies.Num() > MaxDummies) { if (ABBPuppet* Old = Dummies[0].Get()) Old->Destroy(); Dummies.RemoveAt(0); }
}

void ABBPlaytestKit::Tick(float Dt)
{
	Super::Tick(Dt);
	ButtonCooldown -= Dt;
	APlayerController* PC = GetWorld()->GetFirstPlayerController();
	ABBVRPawn* Pawn = PC ? Cast<ABBVRPawn>(PC->GetPawn()) : nullptr;
	ABBGoreTestBlade* S = Sword.Get();
	if (!Pawn) return;

	const FVector BtnTop = Button->GetComponentLocation();
	const FVector Hands[2] = { Pawn->GetHandCollider(true)->GetComponentLocation(), Pawn->GetHandCollider(false)->GetComponentLocation() };
	const FQuat HandRot[2] = { Pawn->GetHandCollider(true)->GetComponentQuat(), Pawn->GetHandCollider(false)->GetComponentQuat() };

	// Button: poke it with a hand or the sword tip.
	bool bPoked = false;
	for (const FVector& H : Hands) if (FVector::Dist(H, BtnTop) < ButtonRadius) bPoked = true;
	if (S && Holder != EHolder::None && FVector::Dist(S->GetActorLocation() + S->GetActorUpVector() * 95.f, BtnTop) < ButtonRadius) bPoked = true;
	Button->SetRelativeLocation(FVector(0, 0, bPoked ? 101.f : 103.f));
	if (bPoked && ButtonCooldown <= 0.f) { ButtonCooldown = 1.f; Summon(BtnTop, Pawn->GetActorLocation()); }

	if (!S) return;
	// Sword: grip near the handle to pick it up, let go to drop it.
	if (Holder == EHolder::None)
	{
		for (int32 i = 0; i < 2; ++i)   // 0 = left, 1 = right
		{
			if (Pawn->GetGrip(i == 0) > 0.6f && FVector::Dist(Hands[i], S->GetActorLocation()) < GrabRadius)
			{
				Holder = i == 0 ? EHolder::Left : EHolder::Right;
				break;
			}
		}
	}
	if (Holder != EHolder::None)
	{
		const int32 i = Holder == EHolder::Left ? 0 : 1;
		if (Pawn->GetGrip(i == 0) < 0.25f) { Holder = EHolder::None; }
		else
		{
			const FVector Fwd = HandRot[i].GetForwardVector(), Right = HandRot[i].GetRightVector();
			S->SetActorLocationAndRotation(Hands[i], FRotationMatrix::MakeFromZX(Fwd, Right).ToQuat());   // blade points where the hand points
			return;
		}
	}
	// Loose: fall to the ground (or the stand/pedestal) and stay there.
	FHitResult Hit;
	const FVector A = S->GetActorLocation();
	FCollisionQueryParams Q; Q.AddIgnoredActor(S);
	if (!GetWorld()->LineTraceSingleByChannel(Hit, A, A - FVector(0, 0, 6.f + 400.f * Dt), ECC_Visibility, Q))
		S->SetActorLocation(A - FVector(0, 0, 400.f * Dt));
}
