#include "BBHitboxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkinnedMeshComponent.h"
#include "Engine/SkinnedAsset.h"
#include "AnimationRuntime.h"
#include "DrawDebugHelpers.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "HAL/IConsoleManager.h"

static TAutoConsoleVariable<int32> CVarShowHitboxes(TEXT("bb.ShowHitboxes"), 0, TEXT("1 = draw every player's hit capsules."));

UBBHitboxComponent::UBBHitboxComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickGroup = TG_PostPhysics;

	auto Add = [this](EBBBodyPart Part, FName A, FName B, float Radius, FVector Offset = FVector::ZeroVector, FName B2 = NAME_None, float Extend = 0.f)
	{
		FBBHitboxShape S; S.Part = Part; S.BoneA = A; S.BoneB = B; S.BoneB2 = B2; S.Radius = Radius; S.EndOffset = Offset; S.Extend = Extend;
		Shapes.Add(S);
	};
	// Sized for SK_Player (1.45 m, big head, thick gorilla arms). Hands are generous (6.5 cm): they must cover the grip
	// point in front of the palm, where the controller (and a held weapon) actually is. Legs: see Setup.
	// Radii measured from SK_Player's skin (median distance of each part's vertices from its bone line).
	Add(EBBBodyPart::Head, "head", NAME_None, 19.f, FVector(0, 0, 34.f));
	Add(EBBBodyPart::Torso, "pelvis", "head", 27.f);
	Add(EBBBodyPart::UpperArmL, "upperarm_l", "forearm_l", 10.f);
	Add(EBBBodyPart::ForearmL, "forearm_l", "hand_l", 7.f);
	Add(EBBBodyPart::HandL, "hand_l", "index_01_l", 6.5f, FVector::ZeroVector, "middle_01_l", 1.3f);
	Add(EBBBodyPart::UpperArmR, "upperarm_r", "forearm_r", 10.f);
	Add(EBBBodyPart::ForearmR, "forearm_r", "hand_r", 7.f);
	Add(EBBBodyPart::HandR, "hand_r", "index_01_r", 6.5f, FVector::ZeroVector, "middle_01_r", 1.3f);
	Add(EBBBodyPart::LegL, "leg_l", NAME_None, 9.f);
	Add(EBBBodyPart::LegR, "leg_r", NAME_None, 9.f);
}

void UBBHitboxComponent::Setup(USkinnedMeshComponent* InMesh)
{
	Mesh = InMesh;
	AActor* Owner = GetOwner();
	if (!InMesh || !Owner) return;

	// Leg bones sit at the pelvis centre on this rig; aim each leg capsule out to its side and down to the floor.
	if (const USkinnedAsset* Asset = InMesh->GetSkinnedAsset())
	{
		const FReferenceSkeleton& Ref = Asset->GetRefSkeleton();
		const int32 UL = Ref.FindBoneIndex("upperarm_l");
		if (UL != INDEX_NONE)
		{
			FVector Side = FAnimationRuntime::GetComponentSpaceTransformRefPose(Ref, UL).GetLocation();
			Side.Z = 0.f; Side = Side.GetSafeNormal();
			for (FBBHitboxShape& S : Shapes)
			{
				if (S.Part == EBBBodyPart::LegL && S.EndOffset.IsZero()) S.EndOffset = Side * 15.f + FVector(0, 0, -4.f);
				if (S.Part == EBBBodyPart::LegR && S.EndOffset.IsZero()) S.EndOffset = -Side * 15.f + FVector(0, 0, -4.f);
			}
		}
	}

	for (UCapsuleComponent* C : Capsules) if (C) C->DestroyComponent();
	Capsules.Reset();
	Enabled.Init(true, Shapes.Num());
	CurA.Init(FVector::ZeroVector, Shapes.Num());
	CurB.Init(FVector::ZeroVector, Shapes.Num());
	for (int32 i = 0; i < Shapes.Num(); ++i)
	{
		UCapsuleComponent* C = NewObject<UCapsuleComponent>(Owner, *FString::Printf(TEXT("Hitbox_%s"), *UEnum::GetValueAsString(Shapes[i].Part).RightChop(13)));
		C->SetupAttachment(Owner->GetRootComponent());
		C->SetUsingAbsoluteLocation(true);
		C->SetUsingAbsoluteRotation(true);
		C->SetUsingAbsoluteScale(true);
		C->InitCapsuleSize(Shapes[i].Radius, Shapes[i].Radius);
		// Pawn object: other players' hands climb on it (locomotion sweeps hit Pawn), weapons/limbs collide with it.
		C->SetCollisionObjectType(ECC_Pawn);
		C->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		C->SetCollisionResponseToAllChannels(ECR_Ignore);
		C->SetCollisionResponseToChannel(ECC_PhysicsBody, ECR_Block);
		C->SetCollisionResponseToChannel(ECC_WorldDynamic, ECR_Overlap);
		C->SetGenerateOverlapEvents(true);
		C->SetCanEverAffectNavigation(false);
		C->SetHiddenInGame(true);
		C->ComponentTags.Add("BBHitbox");
		C->RegisterComponent();
		Capsules.Add(C);
	}
	const int32 Cap = FMath::Clamp(FMath::CeilToInt(HistorySeconds * 90.f), 8, 512);
	History.SetNum(Cap);
	HistoryHead = HistoryCount = 0;
	UpdateFromPose();
}

bool UBBHitboxComponent::ComputeSegment(const FBBHitboxShape& S, FVector& OutA, FVector& OutB) const
{
	const USkinnedMeshComponent* M = Mesh.Get();
	if (!M || !M->GetSkinnedAsset()) return false;
	const int32 IA = M->GetBoneIndex(S.BoneA);
	if (IA == INDEX_NONE) return false;
	const FTransform WA = M->GetBoneTransform(IA);
	OutA = WA.GetLocation();
	if (S.BoneB != NAME_None)
	{
		const int32 IB = M->GetBoneIndex(S.BoneB);
		if (IB == INDEX_NONE) return false;
		OutB = M->GetBoneTransform(IB).GetLocation();
		if (S.BoneB2 != NAME_None)
		{
			const int32 IB2 = M->GetBoneIndex(S.BoneB2);
			if (IB2 != INDEX_NONE) OutB = (OutB + M->GetBoneTransform(IB2).GetLocation()) * 0.5f;
		}
	}
	else
	{
		// Offset given in the bone's rest (component-space) frame: carry it with the bone's current rotation.
		const FReferenceSkeleton& Ref = M->GetSkinnedAsset()->GetRefSkeleton();
		const FQuat RestCS = FAnimationRuntime::GetComponentSpaceTransformRefPose(Ref, IA).GetRotation();
		const FQuat Delta = WA.GetRotation() * RestCS.Inverse();
		OutB = OutA + Delta.RotateVector(S.EndOffset * M->GetComponentScale().X);
	}
	if (S.Extend > 0.f) OutB = OutA + (OutB - OutA) * (1.f + S.Extend);
	return true;
}

void UBBHitboxComponent::UpdateFromPose()
{
	for (int32 i = 0; i < Shapes.Num() && i < Capsules.Num(); ++i)
	{
		FVector A, B;
		if (!ComputeSegment(Shapes[i], A, B)) continue;
		CurA[i] = A; CurB[i] = B;
		UCapsuleComponent* C = Capsules[i];
		const FVector Axis = B - A;
		const float Len = Axis.Size();
		const float R = Shapes[i].Radius;
		C->SetCapsuleSize(R, Len * 0.5f + R, false);
		C->SetWorldLocationAndRotation((A + B) * 0.5f, Len > KINDA_SMALL_NUMBER ? FRotationMatrix::MakeFromZ(Axis / Len).ToQuat() : FQuat::Identity);
	}

	// Server: remember where everything was, for rewinding hit checks.
	const AActor* Owner = GetOwner();
	if (Owner && Owner->HasAuthority() && History.Num() > 0 && GetWorld())
	{
		FBBHitboxSnapshot& S = History[HistoryHead];
		S.Time = GetWorld()->GetTimeSeconds();
		S.A = CurA; S.B = CurB;
		HistoryHead = (HistoryHead + 1) % History.Num();
		HistoryCount = FMath::Min(HistoryCount + 1, History.Num());
	}
}

bool UBBHitboxComponent::GetSegment(int32 ShapeIndex, FVector& OutA, FVector& OutB) const
{
	if (!CurA.IsValidIndex(ShapeIndex)) return false;
	OutA = CurA[ShapeIndex]; OutB = CurB[ShapeIndex];
	return true;
}

FBBHitboxHit UBBHitboxComponent::TraceAtTime(FVector Start, FVector End, float Radius, double Time) const
{
	FBBHitboxHit Best;
	const int32 N = Shapes.Num();
	if (N == 0 || CurA.Num() != N) return Best;

	// Pick the pose: now, or interpolated between the two snapshots around Time.
	TArray<FVector, TInlineAllocator<10>> A, B;
	A.Append(CurA); B.Append(CurB);
	if (Time > 0.0 && HistoryCount > 0)
	{
		const int32 Cap = History.Num();
		const FBBHitboxSnapshot* Older = nullptr; const FBBHitboxSnapshot* Newer = nullptr;
		for (int32 k = 0; k < HistoryCount; ++k)
		{
			const FBBHitboxSnapshot& S = History[(HistoryHead - 1 - k + Cap) % Cap]; // newest first
			if (S.Time <= Time) { Older = &S; break; }
			Newer = &S;
		}
		if (!Older) Older = Newer; // older than the history: use the oldest we have
		if (Older && Older->A.Num() == N)
		{
			float Alpha = 0.f;
			if (Newer && Newer != Older && Newer->A.Num() == N && Newer->Time > Older->Time)
				Alpha = float((Time - Older->Time) / (Newer->Time - Older->Time));
			for (int32 i = 0; i < N; ++i)
			{
				A[i] = Newer && Newer != Older ? FMath::Lerp(Older->A[i], Newer->A[i], Alpha) : Older->A[i];
				B[i] = Newer && Newer != Older ? FMath::Lerp(Older->B[i], Newer->B[i], Alpha) : Older->B[i];
			}
		}
	}

	const float Len = FVector::Dist(Start, End);
	for (int32 i = 0; i < N; ++i)
	{
		if (!Enabled.IsValidIndex(i) || !Enabled[i]) continue;
		FVector OnQuery, OnBone;
		FMath::SegmentDistToSegmentSafe(Start, End, A[i], B[i], OnQuery, OnBone);
		const float R = Shapes[i].Radius;
		if (FVector::DistSquared(OnQuery, OnBone) > FMath::Square(R + Radius)) continue;
		const float Along = Len > KINDA_SMALL_NUMBER ? FVector::Dist(Start, OnQuery) / Len : 0.f;
		if (!Best.bHit || Along < Best.Along)
		{
			Best.bHit = true;
			Best.Part = Shapes[i].Part;
			Best.Along = Along;
			const FVector Dir = (OnQuery - OnBone).GetSafeNormal();
			Best.Point = OnBone + (Dir.IsNearlyZero() ? FVector::ZeroVector : Dir * R);
			Best.AlongBone = FVector::Dist(A[i], B[i]) > KINDA_SMALL_NUMBER ? FVector::Dist(A[i], OnBone) / FVector::Dist(A[i], B[i]) : 0.f;
		}
	}
	return Best;
}

bool UBBHitboxComponent::GetPartForComponent(const UPrimitiveComponent* Component, EBBBodyPart& OutPart) const
{
	for (int32 i = 0; i < Capsules.Num(); ++i)
	{
		if (Capsules[i] == Component) { OutPart = Shapes[i].Part; return true; }
	}
	return false;
}

UCapsuleComponent* UBBHitboxComponent::GetCapsule(EBBBodyPart Part) const
{
	for (int32 i = 0; i < Capsules.Num(); ++i) if (Shapes[i].Part == Part) return Capsules[i];
	return nullptr;
}

void UBBHitboxComponent::SetPartEnabled(EBBBodyPart Part, bool bEnabled)
{
	for (int32 i = 0; i < Shapes.Num(); ++i)
	{
		if (Shapes[i].Part != Part) continue;
		if (Enabled.IsValidIndex(i)) Enabled[i] = bEnabled;
		if (Capsules.IsValidIndex(i) && Capsules[i]) Capsules[i]->SetCollisionEnabled(bEnabled ? ECollisionEnabled::QueryAndPhysics : ECollisionEnabled::NoCollision);
	}
}

void UBBHitboxComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	if (!(bDebugDraw || CVarShowHitboxes.GetValueOnGameThread() != 0)) return;
	static const FColor Colors[] = { FColor::Red, FColor::Orange, FColor::Yellow, FColor::Green, FColor::Cyan, FColor::Yellow, FColor::Green, FColor::Cyan, FColor::Blue, FColor::Purple };
	for (int32 i = 0; i < Capsules.Num(); ++i)
	{
		const UCapsuleComponent* C = Capsules[i];
		if (!C || !Enabled[i]) continue;
		DrawDebugCapsule(GetWorld(), C->GetComponentLocation(), C->GetScaledCapsuleHalfHeight(), C->GetScaledCapsuleRadius(),
			C->GetComponentQuat(), Colors[uint8(Shapes[i].Part) % UE_ARRAY_COUNT(Colors)], false, -1.f, 0, 0.5f);
	}
}
