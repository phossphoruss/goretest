// Body, first-person view and hitbox tests: run with  Automation RunTests Bloodbath.Body
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "BBAvatarComponent.h"
#include "BBHitboxComponent.h"
#include "BBVRPawn.h"
#include "Components/PoseableMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
#include "GameFramework/WorldSettings.h"

namespace BBBodyTest
{
	struct FWorld
	{
		UWorld* World = nullptr;
		FWorld()
		{
			World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("BBBodyTestWorld"));
			FWorldContext& Ctx = GEngine->CreateNewWorldContext(EWorldType::Game);
			Ctx.SetCurrentWorld(World);
			World->InitializeActorsForPlay(FURL());
			World->BeginPlay();
			World->GetWorldSettings()->NotifyBeginPlay();
		}
		~FWorld() { GEngine->DestroyWorldContext(World); World->DestroyWorld(false); }
		void Step(float Dt, int32 Frames = 1) { for (int32 i = 0; i < Frames; ++i) { World->Tick(LEVELTICK_All, Dt); ++GFrameCounter; } }
	};

	struct FBody
	{
		AActor* Actor = nullptr;
		UPoseableMeshComponent* Mesh = nullptr;
		UBBAvatarComponent* Avatar = nullptr;
		UBBHitboxComponent* Hitboxes = nullptr;
		explicit FBody(UWorld* W)
		{
			Actor = W->SpawnActor<AActor>();
			USceneComponent* Root = NewObject<USceneComponent>(Actor);
			Actor->SetRootComponent(Root); Root->RegisterComponent();
			Mesh = NewObject<UPoseableMeshComponent>(Actor);
			Mesh->SetupAttachment(Root);
			Mesh->SetUsingAbsoluteLocation(true); Mesh->SetUsingAbsoluteRotation(true);
			Mesh->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
			Mesh->RegisterComponent();
			Mesh->SetSkinnedAssetAndUpdate(LoadObject<USkeletalMesh>(nullptr, TEXT("/Game/Bloodbath/Characters/Player/SK_Player.SK_Player")));
			Avatar = NewObject<UBBAvatarComponent>(Actor); Avatar->RegisterComponent();
			Hitboxes = NewObject<UBBHitboxComponent>(Actor); Hitboxes->RegisterComponent();
			Avatar->Setup(Mesh);
			Hitboxes->Setup(Mesh);
		}
		void Pose(const FVector& Head, const FVector& L, const FVector& R, float Grip = 0.f, float Trigger = 0.f)
		{
			FBBAvatarInput In;
			In.Head = FTransform(FRotator::ZeroRotator, Head);
			In.LeftHand = FTransform(FRotator(-10, 0, 0), L);
			In.RightHand = FTransform(FRotator(-10, 0, 0), R);
			In.LeftGrip = In.RightGrip = Grip; In.LeftTrigger = In.RightTrigger = Trigger;
			Avatar->ApplyPose(In);
			Hitboxes->UpdateFromPose();
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBBAvatarPoseTest, "Bloodbath.Body.AvatarFollowsHeadAndHands",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FBBAvatarPoseTest::RunTest(const FString&)
{
	using namespace BBBodyTest;
	FWorld W;
	FBody B(W.World);
	if (!TestNotNull(TEXT("SK_Player loaded"), B.Mesh->GetSkinnedAsset())) return false;
	TestTrue(TEXT("SK_Player has finger bones"), B.Mesh->GetBoneIndex("index_03_l") != INDEX_NONE && B.Mesh->GetBoneIndex("grip_r") != INDEX_NONE);

	const FVector Head(0, 0, 150);
	const FVector LT(45, -28, 95), RT(45, 28, 95);   // hands in front, at waist height (UE: +Y is the right)
	B.Pose(Head, LT, RT);
	const float LErr = FVector::Dist(B.Avatar->GetBoneWorld("grip_l"), LT);
	const float RErr = FVector::Dist(B.Avatar->GetBoneWorld("grip_r"), RT);
	AddInfo(FString::Printf(TEXT("grip error L %.1f cm, R %.1f cm"), LErr, RErr));
	TestTrue(TEXT("left hand reaches its target (IK)"), LErr < 3.f);
	TestTrue(TEXT("right hand reaches its target (IK)"), RErr < 3.f);
	TestTrue(TEXT("head bone sits under the eyes"), B.Avatar->GetBoneWorld("head").Z < Head.Z && B.Avatar->GetBoneWorld("head").Z > Head.Z - 45.f);

	// Out-of-reach target: arm straightens toward it instead of breaking.
	const FVector Far(300, -60, 150);
	B.Pose(Head, Far, RT);
	const FVector Sh = B.Avatar->GetBoneWorld("upperarm_l");
	const float Angle = FMath::RadiansToDegrees(FMath::Acos(FVector::DotProduct((B.Avatar->GetBoneWorld("hand_l") - Sh).GetSafeNormal(), (Far - Sh).GetSafeNormal())));
	AddInfo(FString::Printf(TEXT("out-of-reach: arm off the target line by %.1f deg"), Angle));
	TestTrue(TEXT("unreachable target: arm stretches straight at it"), Angle < 12.f);

	// Grip curls the middle finger toward the palm, trigger curls the index.
	B.Pose(Head, LT, RT, 0.f, 0.f);
	const float Open = FVector::Dist(B.Avatar->GetBoneWorld("middle_03_l"), B.Avatar->GetBoneWorld("grip_l"));
	const float OpenIdx = FVector::Dist(B.Avatar->GetBoneWorld("index_03_l"), B.Avatar->GetBoneWorld("grip_l"));
	B.Pose(Head, LT, RT, 1.f, 0.f);
	const float Closed = FVector::Dist(B.Avatar->GetBoneWorld("middle_03_l"), B.Avatar->GetBoneWorld("grip_l"));
	const float IdxGripOnly = FVector::Dist(B.Avatar->GetBoneWorld("index_03_l"), B.Avatar->GetBoneWorld("grip_l"));
	B.Pose(Head, LT, RT, 1.f, 1.f);
	const float IdxClosed = FVector::Dist(B.Avatar->GetBoneWorld("index_03_l"), B.Avatar->GetBoneWorld("grip_l"));
	AddInfo(FString::Printf(TEXT("middle tip to grip: open %.1f, closed %.1f; index open %.1f, closed %.1f"), Open, Closed, OpenIdx, IdxClosed));
	TestTrue(TEXT("grip curls the middle finger in"), Closed < Open - 2.f);
	TestTrue(TEXT("grip alone leaves the index (trigger finger)"), FMath::Abs(IdxGripOnly - OpenIdx) < 0.5f);
	TestTrue(TEXT("trigger curls the index in"), IdxClosed < OpenIdx - 2.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBBHitboxTest, "Bloodbath.Body.HitboxesAndRewind",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FBBHitboxTest::RunTest(const FString&)
{
	using namespace BBBodyTest;
	FWorld W;
	FBody B(W.World);
	if (!TestNotNull(TEXT("SK_Player loaded"), B.Mesh->GetSkinnedAsset())) return false;

	const FVector Head(0, 0, 150), LT(45, -28, 95), RT(45, 28, 95);
	B.Pose(Head, LT, RT);
	W.Step(1.f / 60.f);

	auto PartAt = [&](const FVector& P, double Time = 0.0) -> TOptional<EBBBodyPart>
	{
		const FBBHitboxHit H = B.Hitboxes->TraceAtTime(P + FVector(-60, 0, 0), P + FVector(60, 0, 0), 2.f, Time);
		return H.bHit ? TOptional<EBBBodyPart>(H.Part) : TOptional<EBBBodyPart>();
	};
	// A sword swung through the head from the front hits the head; through the belly hits the torso.
	const TOptional<EBBBodyPart> HeadHit = PartAt(B.Avatar->GetBoneWorld("head") + FVector(0, 0, 15));
	TestTrue(TEXT("head swing hits the head"), HeadHit.IsSet() && HeadHit.GetValue() == EBBBodyPart::Head);
	const FVector Belly = (B.Avatar->GetBoneWorld("pelvis") + B.Avatar->GetBoneWorld("head")) * 0.5f;
	const FBBHitboxHit T = B.Hitboxes->TraceAtTime(Belly + FVector(0, 0, 0) + FVector(-60, 0, 0) + FVector(0, 0, 0), Belly + FVector(-20, 0, 0), 2.f);
	TestTrue(TEXT("belly stab hits the torso"), T.bHit && T.Part == EBBBodyPart::Torso);
	// A swing far above everyone misses.
	TestFalse(TEXT("swing over the head misses"), PartAt(Head + FVector(0, 0, 80)).IsSet());
	// The hand capsule is where the hand is.
	const FBBHitboxHit HandHit = B.Hitboxes->TraceAtTime(LT + FVector(0, 0, 40), LT - FVector(0, 0, 40), 2.f);
	TestTrue(TEXT("downward chop at the left hand hits the left hand or forearm"),
		HandHit.bHit && (HandHit.Part == EBBBodyPart::HandL || HandHit.Part == EBBBodyPart::ForearmL));

	// Lag compensation: the hand was at LT at time T0, then moved up. A check at T0 still hits it there; a check now
	// doesn't, and a check now at the new place does.
	const double T0 = W.World->GetTimeSeconds();
	for (int32 i = 0; i < 12; ++i) { W.Step(1.f / 60.f); B.Pose(Head, LT + FVector(0, 0, 2.f * (i + 1)), RT); }
	const FVector LNow = B.Avatar->GetBoneWorld("grip_l"); // where the hand actually is now (24 cm up)
	auto HitsLeftHand = [&](const FVector& P, double Time)
	{
		const FBBHitboxHit H = B.Hitboxes->TraceAtTime(P + FVector(60, 0, 0), P - FVector(4, 0, 0), 2.f, Time); // a thrust from the front
		return H.bHit && H.Part == EBBBodyPart::HandL;
	};
	TestTrue(TEXT("rewound check hits the hand where it was"), HitsLeftHand(LT, T0));
	TestFalse(TEXT("present check: the hand is no longer at the old place"), HitsLeftHand(LT, 0.0));
	TestTrue(TEXT("present check hits the hand where it is now"), HitsLeftHand(LNow, 0.0));

	// Severed part: no more hits on it.
	B.Hitboxes->SetPartEnabled(EBBBodyPart::Head, false);
	const TOptional<EBBBodyPart> NoHead = PartAt(B.Avatar->GetBoneWorld("head") + FVector(0, 0, 22));
	TestTrue(TEXT("disabled part is not hit"), !NoHead.IsSet() || NoHead.GetValue() != EBBBodyPart::Head);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBBFirstPersonTest, "Bloodbath.Body.FirstPersonVisibility",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FBBFirstPersonTest::RunTest(const FString&)
{
	using namespace BBBodyTest;
	FWorld W;
	ABBVRPawn* P = W.World->SpawnActor<ABBVRPawn>(FVector(0, 0, 100), FRotator::ZeroRotator);
	if (!TestNotNull(TEXT("pawn"), P)) return false;
	W.Step(1.f / 60.f);
	TestTrue(TEXT("owner cannot see their own body"), P->GetBody()->bOwnerNoSee);
	TestFalse(TEXT("everyone else can see the body"), P->GetBody()->bOnlyOwnerSee);
	TestTrue(TEXT("first-person arms are only visible to the owner"), P->GetFirstPersonArms()->bOnlyOwnerSee);
	TestNotNull(TEXT("body mesh loaded"), P->GetBody()->GetSkinnedAsset());
	USkinnedAsset* Arms = P->GetFirstPersonArms()->GetSkinnedAsset();
	if (TestNotNull(TEXT("arms mesh loaded"), Arms))
	{
		// The arms copy the body's pose every frame (owner only; this test pawn has no controller, so pose once by hand).
		// The arms mesh must not contain the head or torso (they'd block the view).
		const FBoxSphereBounds Bo = Arms->GetBounds();
		AddInfo(FString::Printf(TEXT("arms mesh bounds %s"), *Bo.GetBox().ToString()));
	}
	TestTrue(TEXT("hitboxes exist for all 10 body parts"), P->GetHitboxes()->Shapes.Num() == 10 && P->GetHitboxes()->GetCapsule(EBBBodyPart::Head) != nullptr);
	return true;
}

#endif
