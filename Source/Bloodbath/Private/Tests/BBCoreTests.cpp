// Automated tests: run with  Automation RunTests Bloodbath
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "BBInjuryComponent.h"
#include "BBHandLocomotionComponent.h"
#include "Components/BoxComponent.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
#include "GameFramework/Actor.h"
#include "GameFramework/WorldSettings.h"

namespace BBTest
{
	struct FTestWorld
	{
		UWorld* World = nullptr;

		FTestWorld()
		{
			World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("BBTestWorld"));
			FWorldContext& Ctx = GEngine->CreateNewWorldContext(EWorldType::Game);
			Ctx.SetCurrentWorld(World);
			World->InitializeActorsForPlay(FURL());
			World->BeginPlay();
			// No game mode in a bare test world: start actor play the way AGameModeBase::StartPlay would.
			World->GetWorldSettings()->NotifyBeginPlay();
		}
		~FTestWorld()
		{
			GEngine->DestroyWorldContext(World);
			World->DestroyWorld(false);
		}

		AActor* AddBox(const FVector& Centre, const FVector& Extent)
		{
			AActor* A = World->SpawnActor<AActor>();
			UBoxComponent* Box = NewObject<UBoxComponent>(A);
			Box->SetBoxExtent(Extent);
			Box->SetCollisionObjectType(ECC_WorldStatic);
			Box->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
			Box->SetCollisionResponseToAllChannels(ECR_Block);
			A->SetRootComponent(Box);
			Box->RegisterComponent();
			A->SetActorLocation(Centre);
			return A;
		}

		void Step(float Dt, int32 Frames = 1)
		{
			for (int32 i = 0; i < Frames; ++i) { World->Tick(LEVELTICK_All, Dt); ++GFrameCounter; } // engine skips ticks already run this frame
		}
	};

	/** A stand-in VR rig: origin + head + two controllers, with locomotion and injury. */
	struct FRig
	{
		AActor* Actor = nullptr;
		USceneComponent* Head = nullptr;
		USceneComponent* L = nullptr;
		USceneComponent* R = nullptr;
		UBBHandLocomotionComponent* Loco = nullptr;
		UBBInjuryComponent* Injury = nullptr;

		FRig(UWorld* World, const FVector& Origin)
		{
			Actor = World->SpawnActor<AActor>();
			USceneComponent* Root = NewObject<USceneComponent>(Actor);
			Actor->SetRootComponent(Root);
			Root->RegisterComponent();
			auto Child = [&](const FVector& Rel)
			{
				USceneComponent* C = NewObject<USceneComponent>(Actor);
				C->SetupAttachment(Root);
				C->SetRelativeLocation(Rel);
				C->RegisterComponent();
				return C;
			};
			Head = Child(FVector(0, 0, 150));
			L = Child(FVector(30, -25, 110));
			R = Child(FVector(30, 25, 110));
			Injury = NewObject<UBBInjuryComponent>(Actor);
			Injury->RegisterComponent();
			Loco = NewObject<UBBHandLocomotionComponent>(Actor);
			Loco->RegisterComponent();
			Actor->SetActorLocation(Origin);
			Loco->Setup(Head, L, R, Injury);
		}
		float EyeZ() const { return Head->GetComponentLocation().Z; }
	};

	FBBHit MakeHit(EBBBodyPart Part, EBBDamageKind Kind, float Speed)
	{
		FBBHit H;
		H.Part = Part; H.Kind = Kind; H.ImpactSpeed = Speed;
		return H;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBBInjuryDamageTest, "Bloodbath.Injury.DamageAndSever",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FBBInjuryDamageTest::RunTest(const FString&)
{
	BBTest::FTestWorld W;
	BBTest::FRig Rig(W.World, FVector::ZeroVector);
	UBBInjuryComponent* I = Rig.Injury;

	TestEqual(TEXT("slow tap does nothing"), I->ApplyHit(BBTest::MakeHit(EBBBodyPart::UpperArmL, EBBDamageKind::Sharp, 100.f)), false);

	I->ApplyHit(BBTest::MakeHit(EBBBodyPart::UpperArmL, EBBDamageKind::Sharp, 1000.f)); // ~36 dmg
	TestTrue(TEXT("cut arm injured"), I->GetPart(EBBBodyPart::UpperArmL).Condition == EBBPartCondition::Injured);
	TestTrue(TEXT("cut arm bleeds"), I->GetPart(EBBBodyPart::UpperArmL).BleedRate > 0.f);
	TestTrue(TEXT("injured arm weaker"), I->GetArmFunction(true) < 1.f && I->GetArmFunction(true) > 0.f);
	TestEqual(TEXT("other arm untouched"), I->GetArmFunction(false), 1.f);

	I->ApplyHit(BBTest::MakeHit(EBBBodyPart::UpperArmL, EBBDamageKind::Sharp, 1800.f)); // over threshold -> severed
	TestTrue(TEXT("upper arm severed"), I->IsSevered(EBBBodyPart::UpperArmL));
	TestTrue(TEXT("forearm went with it"), I->IsSevered(EBBBodyPart::ForearmL));
	TestFalse(TEXT("no left hand"), I->HasHand(true));
	TestEqual(TEXT("left arm useless"), I->GetArmFunction(true), 0.f);
	TestFalse(TEXT("can't hit missing part"), I->ApplyHit(BBTest::MakeHit(EBBBodyPart::HandL, EBBDamageKind::Sharp, 2000.f)));

	// Blunt never severs.
	for (int32 i = 0; i < 5; ++i) I->ApplyHit(BBTest::MakeHit(EBBBodyPart::LegR, EBBDamageKind::Blunt, 2500.f));
	TestTrue(TEXT("blunt cripples, doesn't sever"), I->GetPart(EBBBodyPart::LegR).Condition == EBBPartCondition::Crippled);
	TestTrue(TEXT("crippled leg reduces leg function"), I->GetLegFunction() < 1.f);

	TestTrue(TEXT("still alive"), I->GetVitalState() == EBBVitalState::Alive);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBBInjuryBleedTest, "Bloodbath.Injury.BleedOutAndTreatment",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FBBInjuryBleedTest::RunTest(const FString&)
{
	BBTest::FTestWorld W;
	BBTest::FRig Rig(W.World, FVector::ZeroVector);
	UBBInjuryComponent* I = Rig.Injury;

	I->ApplyHit(BBTest::MakeHit(EBBBodyPart::ForearmR, EBBDamageKind::Sharp, 2000.f)); // sever -> stump bleeds
	TestTrue(TEXT("severed"), I->IsSevered(EBBBodyPart::ForearmR));
	const float Before = I->GetBloodVolume();
	W.Step(0.1f, 100); // 10 s
	TestTrue(TEXT("blood lost over time"), I->GetBloodVolume() < Before - 0.08f);

	I->TreatPart(EBBBodyPart::ForearmR, 1.f);
	TestEqual(TEXT("treatment stops bleeding"), I->GetPart(EBBBodyPart::ForearmR).BleedRate, 0.f);

	// Deep torso stabs until down.
	for (int32 i = 0; i < 6 && I->GetVitalState() == EBBVitalState::Alive; ++i)
		I->ApplyHit(BBTest::MakeHit(EBBBodyPart::Torso, EBBDamageKind::Pierce, 2200.f));
	W.Step(0.1f, 30);
	AddInfo(FString::Printf(TEXT("after torso stabs: blood=%.2f bleed=%.3f/s"), I->GetBloodVolume(), I->GetTotalBleedRate()));
	TestTrue(TEXT("incapacitated"), I->GetVitalState() == EBBVitalState::Incapacitated);
	TestTrue(TEXT("downed player can barely push"), I->GetArmFunction(true) < 0.3f);

	TestTrue(TEXT("revive works"), I->Revive());
	TestTrue(TEXT("back up"), I->GetVitalState() == EBBVitalState::Alive);

	// Untreated: incapacitate again and let them bleed out.
	for (int32 i = 0; i < 6; ++i) I->ApplyHit(BBTest::MakeHit(EBBBodyPart::Torso, EBBDamageKind::Pierce, 2200.f));
	W.Step(0.1f, 2000); // 200 s
	TestTrue(TEXT("bled out"), I->GetVitalState() == EBBVitalState::Dead);
	TestFalse(TEXT("dead take no hits"), I->ApplyHit(BBTest::MakeHit(EBBBodyPart::Head, EBBDamageKind::Blunt, 3000.f)));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBBLocomotionTest, "Bloodbath.Locomotion.ArmMovement",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FBBLocomotionTest::RunTest(const FString&)
{
	BBTest::FTestWorld W;
	W.AddBox(FVector(0, 0, -50), FVector(5000, 5000, 50));        // floor, top at z=0
	W.AddBox(FVector(300, 0, 500), FVector(50, 2000, 500));         // wall, face at x=250
	BBTest::FRig Rig(W.World, FVector(0, 0, 40));
	UBBHandLocomotionComponent* Loco = Rig.Loco;
	const float Dt = 1.f / 72.f;

	AddInfo(FString::Printf(TEXT("diag begunplay=%d actorBegun=%d tickReg=%d tickEn=%d worldTicks=%d"),
		W.World->HasBegunPlay(), Rig.Actor->HasActorBegunPlay(), Loco->PrimaryComponentTick.IsTickFunctionRegistered(),
		Loco->PrimaryComponentTick.IsTickFunctionEnabled(), W.World->ShouldTick()));
	// 1. Hands up in the air: body falls and rests on the floor.
	for (int32 f = 0; f < 4; ++f)
	{
		W.Step(Dt);
		const FBBLocoHand& HL = Loco->GetHand(true); const FBBLocoHand& HR = Loco->GetHand(false);
		AddInfo(FString::Printf(TEXT("diag f%d eye=%.2f vz=%.2f grounded=%d L=%d(%s) R=%d surfL=%s"), f, Rig.EyeZ(), Loco->GetVelocity().Z,
			Loco->IsGrounded(), HL.bTouching, *HL.Position.ToString(), HR.bTouching, HL.Surface.IsValid() ? *HL.Surface->GetPathName() : TEXT("none")));
	}
	W.Step(Dt, 146);
	const float RestEye = Loco->BodyHeight - Loco->BodyRadius;
	AddInfo(FString::Printf(TEXT("rest eye z=%.1f expected~%.1f"), Rig.EyeZ(), RestEye));
	TestTrue(TEXT("lands on floor"), FMath::Abs(Rig.EyeZ() - RestEye) < 3.f);
	TestTrue(TEXT("grounded"), Loco->IsGrounded());

	// 2. Push down on the floor: hands go below the floor -> body rises (jump prep).
	const float StartEye = Rig.EyeZ();
	const FVector RelL0 = Rig.L->GetRelativeLocation();
	const FVector RelR0 = Rig.R->GetRelativeLocation();
	const float FloorHandRelZ = 5.f - Rig.Actor->GetActorLocation().Z; // hand centre at floor+5
	Rig.L->SetRelativeLocation(FVector(RelL0.X, RelL0.Y, FloorHandRelZ - 1.f));
	Rig.R->SetRelativeLocation(FVector(RelR0.X, RelR0.Y, FloorHandRelZ - 1.f));
	W.Step(Dt, 3);
	TestTrue(TEXT("hands touch floor"), Loco->GetHand(true).bTouching && Loco->GetHand(false).bTouching);
	for (int32 i = 0; i < 12; ++i)
	{
		// Shove both hands down 4 cm per frame (~290 cm/s), like a real push.
		Rig.L->AddRelativeLocation(FVector(0, 0, -4.f));
		Rig.R->AddRelativeLocation(FVector(0, 0, -4.f));
		W.Step(Dt);
	}
	AddInfo(FString::Printf(TEXT("after push eye z=%.1f (start %.1f)"), Rig.EyeZ(), StartEye));
	TestTrue(TEXT("pushing down lifts the body"), Rig.EyeZ() > StartEye + 30.f);

	// 3. Release (lift hands): momentum carries the body upward = jump.
	Rig.L->SetRelativeLocation(RelL0 + FVector(0, 0, 40));
	Rig.R->SetRelativeLocation(RelR0 + FVector(0, 0, 40));
	W.Step(Dt);
	AddInfo(FString::Printf(TEXT("launch velocity z=%.1f"), Loco->GetVelocity().Z));
	TestTrue(TEXT("jump has upward velocity"), Loco->GetVelocity().Z > 150.f);
	float Peak = Rig.EyeZ();
	for (int32 i = 0; i < 100; ++i) { W.Step(Dt); Peak = FMath::Max(Peak, Rig.EyeZ()); }
	TestTrue(TEXT("jump rises above push height"), Peak > StartEye + 40.f);
	TestTrue(TEXT("lands again"), FMath::Abs(Rig.EyeZ() - RestEye) < 3.f);

	// 4. Wall push: reach to the wall then push toward it -> body moves away (-X).
	Rig.Actor->SetActorLocation(FVector(250.f - 90.f, 0, Rig.Actor->GetActorLocation().Z));
	Loco->ResetState();
	W.Step(Dt, 5);
	const float WallHandRelX = 250.f - 5.f - Rig.Actor->GetActorLocation().X;
	Rig.R->SetRelativeLocation(FVector(WallHandRelX + 1.f, 25.f, 110.f));
	W.Step(Dt, 2);
	TestTrue(TEXT("right hand on wall"), Loco->GetHand(false).bTouching);
	const float StartX = Rig.Actor->GetActorLocation().X;
	for (int32 i = 0; i < 10; ++i) { Rig.R->AddRelativeLocation(FVector(4.f, 0, 0)); W.Step(Dt); }
	AddInfo(FString::Printf(TEXT("wall push x %.1f -> %.1f"), StartX, Rig.Actor->GetActorLocation().X));
	TestTrue(TEXT("pushing the wall moves body away"), Rig.Actor->GetActorLocation().X < StartX - 25.f);
	TestTrue(TEXT("hand never goes through wall"), Loco->GetHand(false).Position.X < 250.f);

	// 5. Severed left arm: that hand can't push off anything.
	FBBHit Cut; Cut.Part = EBBBodyPart::UpperArmL; Cut.Kind = EBBDamageKind::Sharp; Cut.ImpactSpeed = 2000.f;
	Rig.Injury->ApplyHit(Cut);
	Rig.Actor->SetActorLocation(FVector(0, 0, Rig.Actor->GetActorLocation().Z));
	Rig.R->SetRelativeLocation(RelR0 + FVector(0, 0, 40)); // right hand up in the air
	Loco->ResetState();
	W.Step(Dt, 60);
	const float OneArmStart = Rig.EyeZ();
	Rig.L->SetRelativeLocation(FVector(RelL0.X, RelL0.Y, 5.f - Rig.Actor->GetActorLocation().Z - 1.f));
	W.Step(Dt, 2);
	TestFalse(TEXT("severed hand doesn't touch"), Loco->GetHand(true).bTouching);
	for (int32 i = 0; i < 12; ++i) { Rig.L->AddRelativeLocation(FVector(0, 0, -4.f)); W.Step(Dt); }
	TestTrue(TEXT("severed arm can't lift body"), Rig.EyeZ() < OneArmStart + 2.f);
	return true;
}

#endif
