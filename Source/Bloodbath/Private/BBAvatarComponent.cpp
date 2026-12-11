#include "BBAvatarComponent.h"
#include "Components/PoseableMeshComponent.h"
#include "Engine/SkinnedAsset.h"
#include "AnimationRuntime.h"
#include "Engine/World.h"

UBBAvatarComponent::UBBAvatarComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

void UBBAvatarComponent::Setup(UPoseableMeshComponent* InBody)
{
	Body = InBody;
	bCached = false;
	bHaveYaw = false;
	CacheSkeleton();
}

void UBBAvatarComponent::CacheSkeleton()
{
	UPoseableMeshComponent* B = Body.Get();
	if (!B || !B->GetSkinnedAsset()) return;
	const FReferenceSkeleton& Ref = B->GetSkinnedAsset()->GetRefSkeleton();
	const int32 N = Ref.GetNum();
	RefLocal = Ref.GetRefBonePose();
	Parent.SetNum(N);
	RefCS.SetNum(N);
	for (int32 i = 0; i < N; ++i)
	{
		Parent[i] = Ref.GetParentIndex(i);
		RefCS[i] = Parent[i] == INDEX_NONE ? RefLocal[i] : RefLocal[i] * RefCS[Parent[i]];
	}
	// Which way does the mesh face? Thumbs are on the front of the hands; arms span the sides.
	{
		const int32 UL = Ref.FindBoneIndex("upperarm_l"), UR = Ref.FindBoneIndex("upperarm_r");
		const int32 HL = Ref.FindBoneIndex("hand_l"), HR = Ref.FindBoneIndex("hand_r");
		const int32 TL = Ref.FindBoneIndex("thumb_01_l"), TR = Ref.FindBoneIndex("thumb_01_r");
		FVector Side = (UL != INDEX_NONE && UR != INDEX_NONE) ? RefCS[UL].GetLocation() - RefCS[UR].GetLocation() : FVector::YAxisVector;
		Side.Z = 0.f; Side = Side.GetSafeNormal();
		FVector Fwd = FVector::CrossProduct(FVector::UpVector, Side); // a guess, fixed by the thumbs below
		if (HL != INDEX_NONE && TL != INDEX_NONE && HR != INDEX_NONE && TR != INDEX_NONE)
		{
			FVector T = (RefCS[TL].GetLocation() - RefCS[HL].GetLocation()) + (RefCS[TR].GetLocation() - RefCS[HR].GetLocation());
			T.Z = 0.f; T -= Side * FVector::DotProduct(T, Side);
			if (!T.IsNearlyZero()) Fwd = T.GetSafeNormal();
		}
		MeshFwd = Fwd.GetSafeNormal();
		MeshFix = FQuat::FindBetweenNormals(MeshFwd, FVector::XAxisVector);
	}
	Pelvis = Ref.FindBoneIndex("pelvis");
	Spine = Ref.FindBoneIndex("spine");
	HeadBone = Ref.FindBoneIndex("head");

	Fingers.Reset();
	for (int32 s = 0; s < 2; ++s)
	{
		const TCHAR* S = s == 0 ? TEXT("l") : TEXT("r");
		FArm& A = Arms[s];
		A.Upper = Ref.FindBoneIndex(*FString::Printf(TEXT("upperarm_%s"), S));
		A.Lower = Ref.FindBoneIndex(*FString::Printf(TEXT("forearm_%s"), S));
		A.Hand = Ref.FindBoneIndex(*FString::Printf(TEXT("hand_%s"), S));
		A.Grip = Ref.FindBoneIndex(*FString::Printf(TEXT("grip_%s"), S));
		if (A.Upper == INDEX_NONE || A.Lower == INDEX_NONE || A.Hand == INDEX_NONE) continue;
		A.UpperLen = FVector::Dist(RefCS[A.Upper].GetLocation(), RefCS[A.Lower].GetLocation());
		A.LowerLen = FVector::Dist(RefCS[A.Lower].GetLocation(), RefCS[A.Hand].GetLocation());

		// Rest hand frame: X = wrist -> knuckles, Z = out of the palm (toward the grip point).
		const FVector Wrist = RefCS[A.Hand].GetLocation();
		FVector Knuckles = Wrist + (RefCS[A.Hand].GetLocation() - RefCS[A.Lower].GetLocation()).GetSafeNormal() * 8.f;
		const int32 I1 = Ref.FindBoneIndex(*FString::Printf(TEXT("index_01_%s"), S));
		const int32 M1 = Ref.FindBoneIndex(*FString::Printf(TEXT("middle_01_%s"), S));
		if (I1 != INDEX_NONE && M1 != INDEX_NONE) Knuckles = (RefCS[I1].GetLocation() + RefCS[M1].GetLocation()) * 0.5f;
		const FVector X = (Knuckles - Wrist).GetSafeNormal();
		FVector GripPt = A.Grip != INDEX_NONE ? RefCS[A.Grip].GetLocation() : Knuckles;
		FVector Z = (GripPt - Wrist) - X * FVector::DotProduct(GripPt - Wrist, X);
		Z = Z.IsNearlyZero() ? FVector::UpVector : Z.GetSafeNormal();
		A.HandRestBasis = FRotationMatrix::MakeFromXZ(X, Z).ToQuat();
		A.GripInHand = A.HandRestBasis.UnrotateVector(GripPt - Wrist);

		// Finger joints curl about (bone direction x palm normal): positive angle bends toward the palm.
		const TCHAR* Names[3] = { TEXT("index"), TEXT("middle"), TEXT("thumb") };
		for (int32 k = 0; k < 3; ++k)
		{
			int32 Prev = INDEX_NONE;
			for (int32 j = 1; j <= 3; ++j)
			{
				const int32 Bi = Ref.FindBoneIndex(*FString::Printf(TEXT("%s_0%d_%s"), Names[k], j, S));
				if (Bi == INDEX_NONE) break;
				const int32 Next = j < 3 ? Ref.FindBoneIndex(*FString::Printf(TEXT("%s_0%d_%s"), Names[k], j + 1, S)) : INDEX_NONE;
				FVector Dir = Next != INDEX_NONE ? RefCS[Next].GetLocation() - RefCS[Bi].GetLocation()
				                                 : RefCS[Bi].GetLocation() - (Prev != INDEX_NONE ? RefCS[Prev].GetLocation() : Wrist);
				FVector AxisCS = FVector::CrossProduct(Dir.GetSafeNormal(), Z).GetSafeNormal();
				FFingerBone F; F.Bone = Bi; F.Kind = k; F.bLeft = s == 0;
				F.AxisLocal = RefCS[Bi].GetRotation().UnrotateVector(AxisCS);
				Fingers.Add(F);
				Prev = Bi;
			}
		}
	}
	bCached = Pelvis != INDEX_NONE && HeadBone != INDEX_NONE;
}

void UBBAvatarComponent::RebuildCS()
{
	const TArray<FTransform>& Local = Body->BoneSpaceTransforms;
	PoseCS.SetNum(Local.Num());
	for (int32 i = 0; i < Local.Num(); ++i)
		PoseCS[i] = Parent[i] == INDEX_NONE ? Local[i] : Local[i] * PoseCS[Parent[i]];
}

FQuat UBBAvatarComponent::BoneCS(int32 Bone) const { return PoseCS[Bone].GetRotation(); }
FVector UBBAvatarComponent::BoneLocCS(int32 Bone) const { return PoseCS[Bone].GetLocation(); }

void UBBAvatarComponent::SetBoneCSRotation(int32 Bone, const FQuat& CSRot)
{
	const FQuat ParentCS = Parent[Bone] == INDEX_NONE ? FQuat::Identity : PoseCS[Parent[Bone]].GetRotation();
	Body->BoneSpaceTransforms[Bone].SetRotation((ParentCS.Inverse() * CSRot).GetNormalized());
	RebuildCS();
}

void UBBAvatarComponent::AimBoneCS(int32 Bone, int32 Child, const FVector& TargetCS, const FVector& /*Pole*/)
{
	const FVector Cur = (BoneLocCS(Child) - BoneLocCS(Bone)).GetSafeNormal();
	const FVector Want = (TargetCS - BoneLocCS(Bone)).GetSafeNormal();
	if (Cur.IsNearlyZero() || Want.IsNearlyZero()) return;
	SetBoneCSRotation(Bone, FQuat::FindBetweenNormals(Cur, Want) * BoneCS(Bone));
}

void UBBAvatarComponent::SolveArm(const FArm& A, const FTransform& HandTarget, bool bLeft, const FTransform& CompXf)
{
	if (A.Upper == INDEX_NONE) return;
	// Desired hand frame from the controller: X = forward along the hand, Z = out of the palm (palms face inward).
	const FQuat CtrlCS = CompXf.GetRotation().Inverse() * HandTarget.GetRotation();
	const FVector Xc = CtrlCS.GetAxisX();
	const FVector Zc = bLeft ? CtrlCS.GetAxisY() : -CtrlCS.GetAxisY();
	const FQuat WantBasis = FRotationMatrix::MakeFromXZ(Xc, Zc).ToQuat();
	const FVector GripCS = CompXf.InverseTransformPosition(HandTarget.GetLocation());
	FVector WristCS = GripCS - WantBasis.RotateVector(A.GripInHand);

	// Two-bone IK, elbow bending down, out and a little back.
	const FVector S = BoneLocCS(A.Upper);
	FVector D = WristCS - S;
	float Dist = D.Size();
	const float Reach = A.UpperLen + A.LowerLen - 0.1f;
	if (Dist > Reach) { D = D / Dist * Reach; Dist = Reach; WristCS = S + D; }
	Dist = FMath::Max(Dist, FMath::Abs(A.UpperLen - A.LowerLen) + 0.1f);
	const FVector Dir = D.GetSafeNormal();
	FVector Out = S; Out.Z = 0.f; Out -= MeshFwd * FVector::DotProduct(Out, MeshFwd); Out = Out.GetSafeNormal();
	FVector Pole = -MeshFwd * 0.35f + Out * 0.65f - FVector::UpVector;
	Pole = (Pole - Dir * FVector::DotProduct(Pole, Dir)).GetSafeNormal();
	const float CosA = FMath::Clamp((A.UpperLen * A.UpperLen + Dist * Dist - A.LowerLen * A.LowerLen) / (2.f * A.UpperLen * Dist), -1.f, 1.f);
	const FVector Elbow = S + Dir * A.UpperLen * CosA + Pole * A.UpperLen * FMath::Sqrt(1.f - CosA * CosA);

	AimBoneCS(A.Upper, A.Lower, Elbow, Pole);
	AimBoneCS(A.Lower, A.Hand, WristCS, Pole);
	// Hand: rotate the rest hand frame onto the controller's.
	SetBoneCSRotation(A.Hand, WantBasis * A.HandRestBasis.Inverse() * RefCS[A.Hand].GetRotation());
}

void UBBAvatarComponent::ApplyPose(const FBBAvatarInput& In)
{
	UPoseableMeshComponent* B = Body.Get();
	if (!B || !B->GetSkinnedAsset()) return;
	if (!bCached) CacheSkeleton();
	if (!bCached || B->BoneSpaceTransforms.Num() != RefLocal.Num()) return;

	// Start from the rest pose (keep scales: severed bones stay collapsed).
	for (int32 i = 0; i < RefLocal.Num(); ++i)
	{
		const FVector Keep = B->BoneSpaceTransforms[i].GetScale3D();
		B->BoneSpaceTransforms[i] = RefLocal[i];
		B->BoneSpaceTransforms[i].SetScale3D(Keep);
	}

	// Body turns with the head (smoothed), hangs so the mesh's eyes are at the HMD.
	const float HeadYaw = In.Head.Rotator().Yaw;
	const UWorld* W = GetWorld();
	const float Dt = W ? W->GetDeltaSeconds() : 1.f / 60.f;
	if (!bHaveYaw) { BodyYaw = HeadYaw; bHaveYaw = true; }
	else BodyYaw = FMath::FixedTurn(BodyYaw, HeadYaw, FMath::Abs(FMath::FindDeltaAngleDegrees(BodyYaw, HeadYaw)) * FMath::Clamp(BodyTurnRate * Dt, 0.f, 1.f));
	const FQuat YawQ = FRotator(0.f, BodyYaw, 0.f).Quaternion();
	const FQuat CompQ = YawQ * MeshFix;   // mesh forward -> body forward
	const FTransform CompXf(CompQ, In.Head.GetLocation() - YawQ.RotateVector(EyeInMesh * B->GetComponentScale().X), B->GetComponentScale());
	B->SetWorldTransform(CompXf);
	RebuildCS();

	// Head follows the HMD relative to the body.
	const FQuat HeadRel = CompQ.Inverse() * In.Head.GetRotation() * MeshFix; // head turn, in the mesh's frame
	SetBoneCSRotation(HeadBone, HeadRel * RefCS[HeadBone].GetRotation());

	SolveArm(Arms[0], In.LeftHand, true, CompXf);
	SolveArm(Arms[1], In.RightHand, false, CompXf);

	// Fingers.
	const float Max = FMath::DegreesToRadians(MaxCurlDeg);
	for (const FFingerBone& F : Fingers)
	{
		const float Grip = F.bLeft ? In.LeftGrip : In.RightGrip;
		const float Trig = F.bLeft ? In.LeftTrigger : In.RightTrigger;
		const float Amount = F.Kind == 0 ? Trig : F.Kind == 1 ? Grip : Grip * ThumbCurl;
		if (Amount <= 0.001f) continue;
		FTransform& L = B->BoneSpaceTransforms[F.Bone];
		L.SetRotation((L.GetRotation() * FQuat(F.AxisLocal, FMath::Clamp(Amount, 0.f, 1.f) * Max)).GetNormalized());
	}

	B->MarkRefreshTransformDirty();
	B->RefreshBoneTransforms();
	B->FinalizeBoneTransform();
	RebuildCS();
}

FVector UBBAvatarComponent::GetBoneWorld(FName Bone) const
{
	const UPoseableMeshComponent* B = Body.Get();
	return B ? B->GetBoneLocation(Bone, EBoneSpaces::WorldSpace) : FVector::ZeroVector;
}

void UBBAvatarComponent::ApplyWatchTime(UPoseableMeshComponent* Mesh)
{
	const USkinnedAsset* Asset = Mesh ? Mesh->GetSkinnedAsset() : nullptr;
	if (!Asset) return;
	const FReferenceSkeleton& Ref = Asset->GetRefSkeleton();
	const int32 FA = Ref.FindBoneIndex("forearm_l"), HA = Ref.FindBoneIndex("hand_l");
	if (FA == INDEX_NONE || HA == INDEX_NONE) return;
	auto RefCS = [&Ref](int32 Bi)
	{
		FTransform T = FTransform::Identity;
		for (int32 b = Bi; b != INDEX_NONE; b = Ref.GetParentIndex(b)) T = T * Ref.GetRefBonePose()[b];
		return T;
	};
	const FVector A = RefCS(FA).GetLocation(), H = RefCS(HA).GetLocation();
	// Real local time. Unreal is left-handed: a positive turn about the outward axis is clockwise seen from outside.
	const FDateTime Now = FDateTime::Now();
	const float Sec = Now.GetSecond() + Now.GetMillisecond() / 1000.f;
	const float Min = Now.GetMinute() + Sec / 60.f;
	const float Hour = (Now.GetHour() % 12) + Min / 60.f;
	const float Deg[3] = { Hour * 30.f, Min * 6.f, Sec * 6.f };
	const TCHAR* Names[3] = { TEXT("watch_hour_l"), TEXT("watch_min_l"), TEXT("watch_sec_l") };
	bool bAny = false;
	for (int32 i = 0; i < 3; ++i)
	{
		const int32 WB = Ref.FindBoneIndex(Names[i]);
		if (WB == INDEX_NONE || !Mesh->BoneSpaceTransforms.IsValidIndex(WB)) continue;
		const FTransform WCS = RefCS(WB);
		const FVector Out = (WCS.GetLocation() - FMath::ClosestPointOnSegment(WCS.GetLocation(), A, H)).GetSafeNormal();
		if (Out.IsNearlyZero()) continue;
		const FVector AxisLocal = WCS.GetRotation().UnrotateVector(Out);
		FTransform& WL = Mesh->BoneSpaceTransforms[WB];
		WL.SetRotation((Ref.GetRefBonePose()[WB].GetRotation() * FQuat(AxisLocal, FMath::DegreesToRadians(Deg[i]))).GetNormalized());
		bAny = true;
	}
	if (bAny)
	{
		Mesh->MarkRefreshTransformDirty();
		Mesh->RefreshBoneTransforms();
		Mesh->FinalizeBoneTransform();
		Mesh->MarkRenderTransformDirty();
	}
}
