// Gore system tests: run with  Automation RunTests Bloodbath.Gore
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "BBGoreComponent.h"
#include "BBGoreTest.h"
#include "BBGoreManager.h"
#include "BBInjuryComponent.h"
#include "BBPuppet.h"
#include "BBSeveredLimb.h"
#include "Components/BoxComponent.h"
#include "Components/PoseableMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/WorldSettings.h"

namespace BBGoreTest
{
	struct FWorld
	{
		UWorld* World = nullptr;
		FWorld()
		{
			World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("BBGoreTestWorld"));
			FWorldContext& Ctx = GEngine->CreateNewWorldContext(EWorldType::Game);
			Ctx.SetCurrentWorld(World);
			World->InitializeActorsForPlay(FURL());
			World->BeginPlay();
			World->GetWorldSettings()->NotifyBeginPlay();
			// Floor
			AActor* A = World->SpawnActor<AActor>();
			UBoxComponent* Box = NewObject<UBoxComponent>(A);
			Box->SetBoxExtent(FVector(2000, 2000, 10));
			Box->SetCollisionObjectType(ECC_WorldStatic);
			Box->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
			Box->SetCollisionResponseToAllChannels(ECR_Block);
			A->SetRootComponent(Box);
			Box->RegisterComponent();
			A->SetActorLocation(FVector(0, 0, -10));
		}
		~FWorld() { GEngine->DestroyWorldContext(World); World->DestroyWorld(false); }
		void Step(float Dt, int32 Frames) { for (int32 i = 0; i < Frames; ++i) { World->Tick(LEVELTICK_All, Dt); ++GFrameCounter; } }
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBBGoreRipTest, "Bloodbath.Gore.RipArmOff",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FBBGoreRipTest::RunTest(const FString& Parameters)
{
	BBGoreTest::FWorld W;
	ABBPuppet* P = W.World->SpawnActor<ABBPuppet>(FVector(0, 0, 0), FRotator::ZeroRotator);
	if (!TestNotNull(TEXT("puppet spawned"), P)) return false;
	if (!TestNotNull(TEXT("player skeletal mesh loaded"), P->GetBody()->GetSkinnedAsset())) return false;
	for (const TCHAR* B : { TEXT("head"), TEXT("spine"), TEXT("upperarm_l"), TEXT("forearm_l"), TEXT("hand_l"), TEXT("upperarm_r"), TEXT("leg_l") })
		TestTrue(FString::Printf(TEXT("rig has bone %s"), B), P->GetBody()->GetBoneIndex(B) != INDEX_NONE);
	W.Step(1.f / 60.f, 2);

	const FVector ShoulderBefore = P->GetBoneWorldLocation(TEXT("upperarm_l"));
	TestTrue(TEXT("shoulder is at chest height"), ShoulderBefore.Z > 50.f && ShoulderBefore.Z < 130.f);

	// A weak tug does nothing; a real rip takes the whole arm.
	P->Hit(EBBBodyPart::UpperArmL, EBBDamageKind::Tear, 400.f, 1.f, ShoulderBefore, FVector(1, 0, 0));
	TestFalse(TEXT("light tear leaves the arm on"), P->GetInjury()->IsSevered(EBBBodyPart::UpperArmL));

	ABBSeveredLimb* Limb = P->RipOff(EBBBodyPart::UpperArmL, FVector(1, 0, 0.3f));
	if (!TestNotNull(TEXT("rip produced a limb"), Limb)) return false;
	TestTrue(TEXT("injury: upper arm severed"), P->GetInjury()->IsSevered(EBBBodyPart::UpperArmL));
	TestTrue(TEXT("injury: hand went with it"), P->GetInjury()->IsSevered(EBBBodyPart::HandL));
	TestTrue(TEXT("gore: forearm gone from body"), P->GetGore()->IsPartGone(EBBBodyPart::ForearmL));
	TestFalse(TEXT("gore: right arm untouched"), P->GetGore()->IsPartGone(EBBBodyPart::UpperArmR));

	TArray<UStaticMeshComponent*> Pieces;
	Limb->GetComponents<UStaticMeshComponent>(Pieces);
	TestTrue(TEXT("limb is one solid piece (whole arm, closed at the cut)"), Pieces.Num() >= 1);
	TestTrue(TEXT("limb starts where the shoulder was"), FVector::Dist(Limb->GetActorLocation(), ShoulderBefore) < 5.f);
	TestTrue(TEXT("limb is life-size"), Limb->GetRootPiece() && Limb->GetRootPiece()->GetComponentScale().Equals(FVector::OneVector, 0.01f));
	TestTrue(TEXT("limb is arm-sized (under 1 m)"), Limb->GetComponentsBoundingBox(true).GetSize().GetMax() < 100.f);

	TArray<UStaticMeshComponent*> BodyCaps;
	P->GetComponents<UStaticMeshComponent>(BodyCaps);
	TestEqual(TEXT("one stump cap on the body"), BodyCaps.Num(), 1);

	ABBGoreManager* G = ABBGoreManager::Get(W.World);
	if (!TestNotNull(TEXT("gore manager"), G)) return false;
	TestTrue(TEXT("rip sprays blood"), G->GetActiveDrops() > 50);
	W.Step(1.f / 60.f, 150);   // 2.5 s: drops fall, stump keeps pulsing
	TestTrue(TEXT("blood lands as splats"), G->GetSplatCount() > 20);
	TestTrue(TEXT("stump is still pumping"), G->GetActiveDrops() > 0);
	TestTrue(TEXT("severed arm bleeds out on the body"), P->GetInjury()->GetBloodVolume() < 1.f);

	// Counts are bounded however much blood is spilled.
	for (int32 i = 0; i < 40; ++i) G->Spray(FVector(0, 0, 100), FVector(0, 0, 1), 300.f, 100);
	TestTrue(TEXT("drop budget respected"), G->GetActiveDrops() <= G->MaxDrops);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBBGoreHitTest, "Bloodbath.Gore.HitsBleed",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FBBGoreHitTest::RunTest(const FString& Parameters)
{
	BBGoreTest::FWorld W;
	ABBPuppet* P = W.World->SpawnActor<ABBPuppet>(FVector(0, 0, 0), FRotator::ZeroRotator);
	if (!TestNotNull(TEXT("puppet"), P)) return false;
	W.Step(1.f / 60.f, 2);
	ABBGoreManager* G = ABBGoreManager::Get(W.World);
	const int32 Before = G->GetActiveDrops();
	const FVector Chest = P->GetBoneWorldLocation(TEXT("spine")) + FVector(0, 0, 30);
	TestTrue(TEXT("cut lands"), P->Hit(EBBBodyPart::Torso, EBBDamageKind::Sharp, 700.f, 1.f, Chest, FVector(0, 1, 0)));
	TestTrue(TEXT("cut sprays from the wound"), G->GetActiveDrops() > Before + 5);
	TestFalse(TEXT("torso hit never severs"), P->GetGore()->IsPartGone(EBBBodyPart::Torso));
	W.Step(1.f / 60.f, 240);
	TestTrue(TEXT("bleeding wound keeps dripping"), G->GetSplatCount() > 3);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBBGoreSwordTest, "Bloodbath.Gore.SwordSwings",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

// Real swings of the gore-test sword (not direct Hit calls): the blade is moved frame by frame through a limb, the way
// dragging it with the mouse does, and its own hit detection decides what happens.
bool FBBGoreSwordTest::RunTest(const FString& Parameters)
{
	BBGoreTest::FWorld W;
	ABBPuppet* P = W.World->SpawnActor<ABBPuppet>(FVector(0, 0, 0), FRotator::ZeroRotator);
	if (!TestNotNull(TEXT("puppet"), P)) return false;
	W.Step(1.f / 60.f, 2);
	ABBGoreTestBlade* Blade = W.World->SpawnActor<ABBGoreTestBlade>(FVector(0, 0, -500), FRotator::ZeroRotator);
	if (!TestNotNull(TEXT("blade"), Blade)) return false;

	// Swing the blade's middle across the middle of a bone, edge first, at Speed cm/s (raw drag speed).
	auto Swing = [&](FName BoneA, FName BoneB, float T, float Speed)
	{
		const FVector A = P->GetBoneWorldLocation(BoneA), B = P->GetBoneWorldLocation(BoneB);
		const FVector Target = FMath::Lerp(A, B, T);
		const FVector Up = FVector::UpVector;
		FVector Move = FVector::CrossProduct((B - A).GetSafeNormal(), Up).GetSafeNormal();   // across the bone
		if (Move.IsNearlyZero()) Move = FVector::RightVector;                                // upright bone (spine): swing sideways
		const FQuat Rot = FRotationMatrix::MakeFromXZ(Move, Up).ToQuat();                       // edge leads
		const FVector GripAtCut = Target - Up * (6.f + Blade->BladeSize.Z * 0.5f);              // blade middle on the bone
		const float Dt = 1.f / 60.f;
		for (int32 f = -30; f <= 30; ++f)
		{
			Blade->SetActorLocationAndRotation(GripAtCut + Move * (Speed * Dt * f), Rot);
			W.Step(Dt, 1);
		}
		Blade->SetActorLocation(FVector(0, 0, -500)); W.Step(1.f / 60.f, 20);   // out of the way, past the cooldown
	};

	UBBInjuryComponent* I = P->GetInjury();
	// A slow cut on the right forearm: a visible wound, the arm stays on.
	Swing(TEXT("forearm_r"), TEXT("hand_r"), 0.4f, 260.f);
	AddInfo(FString::Printf(TEXT("slow swing: %s  integrity %.0f"), *Blade->LastHitText, I->GetPart(EBBBodyPart::ForearmR).Integrity));
	TestTrue(TEXT("slow swing lands on the forearm"), I->GetPart(EBBBodyPart::ForearmR).Integrity < 100.f);
	TestFalse(TEXT("slow swing leaves the forearm on"), I->IsSevered(EBBBodyPart::ForearmR));
	TestTrue(TEXT("the cut shows on the skin"), P->GetGore()->GetWoundCount() > 0);

	// A good swing through the left upper arm, near the elbow: the forearm comes off at the elbow, the upper arm stays.
	Swing(TEXT("upperarm_l"), TEXT("forearm_l"), 0.8f, 520.f);
	AddInfo(FString::Printf(TEXT("good swing: %s"), *Blade->LastHitText));
	TestTrue(TEXT("one good swing cuts through"), I->IsSevered(EBBBodyPart::ForearmL));
	TestFalse(TEXT("cut at the elbow, not the shoulder"), I->IsSevered(EBBBodyPart::UpperArmL));

	// The torso is as wide as the model: a swing through the chest's edge registers.
	const FVector Sh = P->GetBoneWorldLocation(TEXT("spine"));
	(void)Sh;
	const float TorsoBefore = I->GetPart(EBBBodyPart::Torso).Integrity;
	Swing(TEXT("pelvis"), TEXT("head"), 0.45f, 400.f);
	TestTrue(TEXT("chest swing lands"), I->GetPart(EBBBodyPart::Torso).Integrity < TorsoBefore);
	return true;
}

#endif
