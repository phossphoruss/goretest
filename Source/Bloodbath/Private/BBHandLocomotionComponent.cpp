#include "BBHandLocomotionComponent.h"
#include "BBInjuryComponent.h"
#include "Components/SceneComponent.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "CollisionQueryParams.h"

namespace
{
	FCollisionObjectQueryParams LocoObjects()
	{
		FCollisionObjectQueryParams P;
		P.AddObjectTypesToQuery(ECC_WorldStatic);
		P.AddObjectTypesToQuery(ECC_WorldDynamic);
		P.AddObjectTypesToQuery(ECC_PhysicsBody);
		P.AddObjectTypesToQuery(ECC_Pawn); // other players are climbable too
		return P;
	}
}

UBBHandLocomotionComponent::UBBHandLocomotionComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	// Run after input/tracking have updated the controller components this frame.
	PrimaryComponentTick.TickGroup = TG_PrePhysics;
}

void UBBHandLocomotionComponent::BeginPlay()
{
	Super::BeginPlay();
	ResetState();
}

void UBBHandLocomotionComponent::Setup(USceneComponent* InHead, USceneComponent* InLeftController, USceneComponent* InRightController, UBBInjuryComponent* InInjury)
{
	Head = InHead;
	LeftController = InLeftController;
	RightController = InRightController;
	Injury = InInjury;
	ResetState();
}

void UBBHandLocomotionComponent::ResetState()
{
	Left = FBBLocoHand();
	Right = FBBLocoHand();
	Velocity = FVector::ZeroVector;
	bWasTouching = false;
	bBodyGrounded = false;
	HistoryIndex = HistoryCount = 0;
}

void UBBHandLocomotionComponent::ScaleTuning(float S)
{
	HandRadius *= S; BodyRadius *= S; BodyHeight *= S; HeadClearance *= S;
	Gravity *= S; MaxLaunchSpeed *= S; MaxFallSpeed *= S; MaxArmStretch *= S;
}

void UBBHandLocomotionComponent::BodyExtents(float& OutBottom, float& OutTop) const
{
	// The collider stands on the tracked floor (the pawn's origin) and ends HeadClearance below the eyes, so the
	// hands reach the real ground whatever the player's height, and the head itself never collides.
	const float EyeZ = Head.IsValid() ? Head->GetComponentLocation().Z : GetOwner()->GetActorLocation().Z + BodyHeight;
	const float FeetZ = GetOwner()->GetActorLocation().Z;
	float Bottom = FeetZ - EyeZ;                       // negative: below the eyes
	if (-Bottom < BodyRadius * 2.f + HeadClearance + 10.f) Bottom = -BodyHeight;   // crouched/odd tracking: fall back
	OutBottom = Bottom;
	OutTop = -HeadClearance;
}

FVector UBBHandLocomotionComponent::BodyCentre() const
{
	const FVector Eye = Head.IsValid() ? Head->GetComponentLocation() : GetOwner()->GetActorLocation();
	float Bottom, Top;
	BodyExtents(Bottom, Top);
	return Eye + FVector(0, 0, (Bottom + Top) * 0.5f);
}

void UBBHandLocomotionComponent::UpdateHandStrength()
{
	if (const UBBInjuryComponent* Inj = Injury.Get())
	{
		Left.Strength = Inj->GetArmFunction(true);
		Right.Strength = Inj->GetArmFunction(false);
		if (Inj->GetVitalState() == EBBVitalState::Dead) Left.Strength = Right.Strength = 0.f;
	}
	else
	{
		Left.Strength = Right.Strength = 1.f;
	}
}

FVector UBBHandLocomotionComponent::StepHand(FBBLocoHand& Hand, const FVector& Target, bool bLeft, float DeltaTime)
{
	if (!Hand.bInitialised)
	{
		Hand.Position = Target;
		Hand.bInitialised = true;
	}

	if (Hand.Strength <= KINDA_SMALL_NUMBER)
	{
		// Missing/useless arm: hand passes through the world and never pushes.
		Hand.bTouching = false;
		Hand.Position = Target;
		return FVector::ZeroVector;
	}

	FVector End = Target;
	if (Hand.bTouching)
	{
		// Probe slightly into the surface so a hand resting still stays in contact.
		End -= Hand.SurfaceNormal * 1.f;
	}
	if (FVector::DistSquared(Hand.Position, End) < FMath::Square(JitterThreshold) && !Hand.bTouching)
	{
		return FVector::ZeroVector;
	}

	FCollisionQueryParams Params(SCENE_QUERY_STAT(BBHandSweep), false, GetOwner());
	FHitResult Hit;
	const bool bHit = GetWorld()->SweepSingleByObjectType(Hit, Hand.Position, End, FQuat::Identity, LocoObjects(),
		FCollisionShape::MakeSphere(HandRadius), Params);

	if (!bHit)
	{
		Hand.bTouching = false;
		Hand.Surface = nullptr;
		Hand.Position = Target;
		return FVector::ZeroVector;
	}

	FVector Contact = Hit.Location;
	if (Hit.bStartPenetrating)
	{
		Contact = Hand.Position + Hit.Normal * (Hit.PenetrationDepth + 0.1f);
	}

	if (!Hand.bTouching)
	{
		const float Speed = DeltaTime > 0.f ? FVector::Dist(Hand.Position, Target) / DeltaTime : 0.f;
		OnHandContact.Broadcast(bLeft, Hit.ImpactPoint, Speed);
	}
	Hand.bTouching = true;
	Hand.SurfaceNormal = Hit.Normal;
	Hand.Surface = Hit.GetComponent();
	Hand.Position = Contact;

	FVector Push = Contact - Target;
	if (Push.SizeSquared() > FMath::Square(MaxArmStretch))
	{
		Push = Push.GetClampedToMaxSize(MaxArmStretch);
	}
	// A weak arm moves the body less; the rest of the motion is the hand slipping.
	return Push * Hand.Strength;
}

FVector UBBHandLocomotionComponent::MoveBody(const FVector& Delta)
{
	if (Delta.IsNearlyZero(0.001f)) return FVector::ZeroVector;

	AActor* Owner = GetOwner();
	FCollisionQueryParams Params(SCENE_QUERY_STAT(BBBodySweep), false, Owner);
	float BodyBottom, BodyTop;
	BodyExtents(BodyBottom, BodyTop);
	const FCollisionShape Body = FCollisionShape::MakeCapsule(BodyRadius, FMath::Max(BodyRadius, (BodyTop - BodyBottom) * 0.5f));
	const float FloorZ = FMath::Cos(FMath::DegreesToRadians(MaxFloorAngle));

	FVector Applied = FVector::ZeroVector;
	FVector Remaining = Delta;
	FVector Start = BodyCentre();

	for (int32 Iter = 0; Iter < 3 && !Remaining.IsNearlyZero(0.001f); ++Iter)
	{
		FHitResult Hit;
		if (!GetWorld()->SweepSingleByObjectType(Hit, Start, Start + Remaining, FQuat::Identity, LocoObjects(), Body, Params))
		{
			Applied += Remaining;
			break;
		}
		if (Hit.bStartPenetrating)
		{
			// Push out of whatever we're stuck in, then stop this frame.
			Applied += Hit.Normal * (Hit.PenetrationDepth + 0.1f);
			break;
		}
		const FVector Moved = Remaining * FMath::Max(Hit.Time - 0.01f, 0.f);
		Applied += Moved;
		Start += Moved;
		if (Hit.ImpactNormal.Z >= FloorZ) bBodyGrounded = true;
		// Slide along the surface with what's left.
		Remaining = FVector::VectorPlaneProject(Remaining - Moved, Hit.ImpactNormal);
		// Remove the blocked part of the velocity too.
		const float Into = FVector::DotProduct(Velocity, Hit.ImpactNormal);
		if (Into < 0.f) Velocity -= Hit.ImpactNormal * Into;
	}

	Owner->AddActorWorldOffset(Applied, false);
	return Applied;
}

void UBBHandLocomotionComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	const APawn* Pawn = Cast<APawn>(GetOwner());
	if (Pawn && !Pawn->IsLocallyControlled()) return; // remote copies are driven by replication
	if (!Head.IsValid() || !LeftController.IsValid() || !RightController.IsValid() || DeltaTime <= 0.f) return;
	DeltaTime = FMath::Min(DeltaTime, 1.f / 30.f); // hitches must not launch players

	UpdateHandStrength();
	bBodyGrounded = false;

	const FVector PushL = StepHand(Left, LeftController->GetComponentLocation(), true, DeltaTime);
	const FVector PushR = StepHand(Right, RightController->GetComponentLocation(), false, DeltaTime);

	if (!StickVelocity.IsNearlyZero()) MoveBody(StickVelocity * DeltaTime);   // thumbstick walking
	const bool bTouching = Left.bTouching || Right.bTouching;
	if (bTouching)
	{
		// Both hands on something: average so neither hand dominates.
		const int32 N = (Left.bTouching ? 1 : 0) + (Right.bTouching ? 1 : 0);
		const FVector Push = (PushL + PushR) / float(N);
		const FVector Applied = MoveBody(Push);

		History[HistoryIndex] = Applied / DeltaTime;
		HistoryIndex = (HistoryIndex + 1) % HistorySize;
		HistoryCount = FMath::Min(HistoryCount + 1, HistorySize);
		Velocity = FVector::ZeroVector; // hands hold the body
	}
	else
	{
		if (bWasTouching && HistoryCount > 0)
		{
			FVector Sum = FVector::ZeroVector;
			for (int32 i = 0; i < HistoryCount; ++i) Sum += History[i];
			Velocity = (Sum / float(HistoryCount) * LaunchMultiplier).GetClampedToMaxSize(MaxLaunchSpeed);
			HistoryIndex = HistoryCount = 0;
		}

		Velocity.Z = FMath::Max(Velocity.Z - Gravity * DeltaTime, -MaxFallSpeed);
		const float Drag = FMath::Clamp(1.f - AirDrag * DeltaTime, 0.f, 1.f);
		Velocity.X *= Drag;
		Velocity.Y *= Drag;

		MoveBody(Velocity * DeltaTime);

		if (bBodyGrounded)
		{
			if (Velocity.Z < 0.f) Velocity.Z = 0.f;
			const float Fr = FMath::Clamp(1.f - GroundFriction * DeltaTime, 0.f, 1.f);
			Velocity.X *= Fr;
			Velocity.Y *= Fr;
		}
	}
	bWasTouching = bTouching;
}
