#include "BBPuppet.h"
#include "BBGoreComponent.h"
#include "BBInjuryComponent.h"
#include "BBSeveredLimb.h"
#include "BBHitboxComponent.h"
#include "Components/PoseableMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "AnimationRuntime.h"
#include "UObject/ConstructorHelpers.h"

ABBPuppet::ABBPuppet()
{
	PrimaryActorTick.bCanEverTick = true; // keeps the hitboxes on the (posed) body
	Body = CreateDefaultSubobject<UPoseableMeshComponent>(TEXT("Body"));
	RootComponent = Body;
	static ConstructorHelpers::FObjectFinder<USkeletalMesh> SK(TEXT("/Game/Bloodbath/Characters/Player/SK_Player.SK_Player"));
	if (SK.Succeeded()) Body->SetSkinnedAssetAndUpdate(SK.Object);
	Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Injury = CreateDefaultSubobject<UBBInjuryComponent>(TEXT("Injury"));
	Gore = CreateDefaultSubobject<UBBGoreComponent>(TEXT("Gore"));
	Gore->bTickInEditor = true;
	Hitboxes = CreateDefaultSubobject<UBBHitboxComponent>(TEXT("Hitboxes"));
}

void ABBPuppet::BeginPlay()
{
	Super::BeginPlay();
	Hitboxes->Setup(Body);
	Injury->OnPartSevered.AddDynamic(this, &ABBPuppet::HandleSevered);
}

void ABBPuppet::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (Hitboxes) Hitboxes->UpdateFromPose();
}

void ABBPuppet::HandleSevered(EBBBodyPart Part, FVector Direction)
{
	// The cut-off piece is its own physics actor now: the body can't be hit there any more.
	TArray<EBBBodyPart> Gone;
	BBBody::GetDistalParts(Part, Gone);
	for (EBBBodyPart P : Gone) Hitboxes->SetPartEnabled(P, false);
}

void ABBPuppet::SetBoneDelta(FName Bone, FRotator Delta)
{
	const int32 I = Body->GetBoneIndex(Bone);
	if (!Body->GetSkinnedAsset() || !Body->BoneSpaceTransforms.IsValidIndex(I)) return;
	const FTransform& RefLocal = Body->GetSkinnedAsset()->GetRefSkeleton().GetRefBonePose()[I];
	Body->BoneSpaceTransforms[I].SetRotation(Delta.Quaternion() * RefLocal.GetRotation());
	Body->MarkRefreshTransformDirty();
}

void ABBPuppet::AimBone(FName Bone, FVector WorldTarget)
{
	const int32 I = Body->GetBoneIndex(Bone);
	if (!Body->GetSkinnedAsset() || I == INDEX_NONE) return;
	const FReferenceSkeleton& Ref = Body->GetSkinnedAsset()->GetRefSkeleton();
	// Rest direction of the bone in component space: toward its first child.
	int32 Child = INDEX_NONE;
	for (int32 c = I + 1; c < Ref.GetNum(); ++c) if (Ref.GetParentIndex(c) == I) { Child = c; break; }
	if (Child == INDEX_NONE) return;
	const FTransform BoneRefCS = FAnimationRuntime::GetComponentSpaceTransformRefPose(Ref, I);
	const FTransform ChildRefCS = FAnimationRuntime::GetComponentSpaceTransformRefPose(Ref, Child);
	const FVector RestDirCS = (ChildRefCS.GetLocation() - BoneRefCS.GetLocation()).GetSafeNormal();
	// Parent's current component-space rotation (from the live pose).
	const int32 Parent = Ref.GetParentIndex(I);
	Body->RefreshBoneTransforms();
	const FQuat ParentCS = Parent == INDEX_NONE ? FQuat::Identity : Body->GetBoneTransform(Parent, FTransform::Identity).GetRotation();
	const FVector BoneLocCS = Body->GetBoneTransform(I, FTransform::Identity).GetLocation();
	const FVector TargetCS = Body->GetComponentTransform().InverseTransformPosition(WorldTarget);
	const FVector WantCS = (TargetCS - BoneLocCS).GetSafeNormal();
	if (WantCS.IsNearlyZero()) return;
	// Bone's rest CS rotation if the parent were posed as it is now, then the swing that points it at the target.
	const FQuat ParentRefCS = Parent == INDEX_NONE ? FQuat::Identity : FAnimationRuntime::GetComponentSpaceTransformRefPose(Ref, Parent).GetRotation();
	const FQuat Carry = ParentCS * ParentRefCS.Inverse();
	const FVector CurDirCS = Carry.RotateVector(RestDirCS);
	const FQuat Swing = FQuat::FindBetweenNormals(CurDirCS, WantCS);
	const FQuat NewCS = Swing * Carry * BoneRefCS.GetRotation();
	Body->BoneSpaceTransforms[I].SetRotation(ParentCS.Inverse() * NewCS);
	Body->MarkRefreshTransformDirty();
	Body->RefreshBoneTransforms();
}

void ABBPuppet::ResetPose()
{
	if (!Body->GetSkinnedAsset()) return;
	const TArray<FTransform>& RefPose = Body->GetSkinnedAsset()->GetRefSkeleton().GetRefBonePose();
	for (int32 i = 0; i < Body->BoneSpaceTransforms.Num() && i < RefPose.Num(); ++i)
	{
		const FVector Keep = Body->BoneSpaceTransforms[i].GetScale3D(); // severed bones stay collapsed
		Body->BoneSpaceTransforms[i] = RefPose[i];
		Body->BoneSpaceTransforms[i].SetScale3D(Keep);
	}
	Body->MarkRefreshTransformDirty();
}

FVector ABBPuppet::GetBoneWorldLocation(FName Bone) const
{
	return Body->GetBoneLocation(Bone, EBoneSpaces::WorldSpace);
}

bool ABBPuppet::Hit(EBBBodyPart Part, EBBDamageKind Kind, float ImpactSpeed, float Severity, FVector Point, FVector Direction, float AlongBone)
{
	FBBHit H;
	H.AlongBone = AlongBone;
	H.Part = Part; H.Kind = Kind; H.ImpactSpeed = ImpactSpeed; H.Severity = Severity;
	H.ImpactPoint = Point; H.ImpactDirection = Direction; H.Instigator = nullptr;
	return Injury->ApplyHit(H);
}

ABBSeveredLimb* ABBPuppet::RipOff(EBBBodyPart Part, FVector PullDirection)
{
	const FVector At = GetBoneWorldLocation(Gore->GetBoneForPart(Part));
	Hit(Part, EBBDamageKind::Tear, 1400.f, 1.f, At, PullDirection);
	// Outside play (editor previews) the gore component isn't bound to injury events yet: cut it directly.
	if (Injury->IsSevered(Part) && !Gore->IsPartGone(Part)) Gore->SeverPart(Part, PullDirection);
	return Gore->IsPartGone(Part) ? Gore->GetLastSeveredLimb() : nullptr;
}
