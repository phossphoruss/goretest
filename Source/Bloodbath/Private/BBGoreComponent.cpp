#include "BBGoreComponent.h"
#include "BBGoreManager.h"
#include "BBInjuryComponent.h"
#include "BBSeveredLimb.h"
#include "Components/PoseableMeshComponent.h"
#include "Components/SkinnedMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/SkinnedAsset.h"
#include "Engine/StaticMesh.h"
#include "AnimationRuntime.h"
#include "UObject/ConstructorHelpers.h"
#include "BBHitboxComponent.h"
#include "Components/DecalComponent.h"
#include "Materials/MaterialInstanceDynamic.h"

UBBGoreComponent::UBBGoreComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	bTickInEditor = true;

	PartBones = {
		{ EBBBodyPart::Head, TEXT("head") }, { EBBBodyPart::Torso, TEXT("spine") },
		{ EBBBodyPart::UpperArmL, TEXT("upperarm_l") }, { EBBBodyPart::ForearmL, TEXT("forearm_l") }, { EBBBodyPart::HandL, TEXT("hand_l") },
		{ EBBBodyPart::UpperArmR, TEXT("upperarm_r") }, { EBBBodyPart::ForearmR, TEXT("forearm_r") }, { EBBBodyPart::HandR, TEXT("hand_r") },
		{ EBBBodyPart::LegL, TEXT("leg_l") }, { EBBBodyPart::LegR, TEXT("leg_r") } };

	const TPair<EBBBodyPart, const TCHAR*> Pieces[] = {
		{ EBBBodyPart::Head, TEXT("head") },
		{ EBBBodyPart::UpperArmL, TEXT("upperarm_l") }, { EBBBodyPart::ForearmL, TEXT("forearm_l") }, { EBBBodyPart::HandL, TEXT("hand_l") },
		{ EBBBodyPart::UpperArmR, TEXT("upperarm_r") }, { EBBBodyPart::ForearmR, TEXT("forearm_r") }, { EBBBodyPart::HandR, TEXT("hand_r") },
		{ EBBBodyPart::LegL, TEXT("leg_l") }, { EBBBodyPart::LegR, TEXT("leg_r") } };
	for (const auto& P : Pieces)
	{
		const FString Path = FString::Printf(TEXT("/Game/Bloodbath/Characters/Player/Gore/SM_Gore_%s.SM_Gore_%s"), P.Value, P.Value);
		ConstructorHelpers::FObjectFinder<UStaticMesh> F(*Path);
		if (F.Succeeded()) PieceMeshes.Add(P.Key, F.Object);
	}
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cap(TEXT("/Game/Bloodbath/Gore/SM_StumpDisc.SM_StumpDisc"));
	if (Cap.Succeeded()) StumpCapMesh = Cap.Object;
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> Wound(TEXT("/Game/Bloodbath/Gore/M_WoundDecal.M_WoundDecal"));
	if (Wound.Succeeded()) WoundDecalMaterial = Wound.Object;
}

void UBBGoreComponent::BeginPlay()
{
	Super::BeginPlay();
	ResolveMesh();
	Injury = GetOwner() ? GetOwner()->FindComponentByClass<UBBInjuryComponent>() : nullptr;
	if (Injury)
	{
		Injury->OnPartSevered.AddDynamic(this, &UBBGoreComponent::HandleSevered);
		Injury->OnHitFX.AddDynamic(this, &UBBGoreComponent::HandleHitFX);
		Injury->OnVitalStateChanged.AddDynamic(this, &UBBGoreComponent::HandleVital);
	}
}

USkinnedMeshComponent* UBBGoreComponent::ResolveMesh()
{
	if (!Mesh && GetOwner()) Mesh = GetOwner()->FindComponentByClass<USkinnedMeshComponent>();
	return Mesh;
}

FName UBBGoreComponent::GetBoneForPart(EBBBodyPart Part) const
{
	const FName* B = PartBones.Find(Part);
	return B ? *B : NAME_None;
}

// Measured off SK_Player (Tools: the loop of skin vertices that touches the collapsed bone): where the funnel's mouth sits
// along the outward direction from the joint (negative = back toward the body), and the mouth's radius (SM_StumpDisc is 10 cm).
static float CapOffset(EBBBodyPart Part)
{
	switch (Part)
	{
	case EBBBodyPart::UpperArmL: case EBBBodyPart::UpperArmR: return -7.3f;
	case EBBBodyPart::ForearmL: case EBBBodyPart::ForearmR: return 0.f;
	case EBBBodyPart::HandL: case EBBBodyPart::HandR: return 0.f;
	case EBBBodyPart::Head: return -10.3f;
	default: return 0.f;
	}
}

float UBBGoreComponent::CapScale(EBBBodyPart Part) const
{
	switch (Part)
	{
	case EBBBodyPart::Head: return 1.42f;
	case EBBBodyPart::LegL: case EBBBodyPart::LegR: return 1.6f;
	case EBBBodyPart::UpperArmL: case EBBBodyPart::UpperArmR: return 1.7f;
	case EBBBodyPart::ForearmL: case EBBBodyPart::ForearmR: return 0.9f;
	default: return 0.4f;   // hands: the wrist ring is 4 cm in radius
	}
}

bool UBBGoreComponent::GetJoint(EBBBodyPart Part, FVector& OutLocation, FVector& OutDir)
{
	USkinnedMeshComponent* M = ResolveMesh();
	const FName Bone = GetBoneForPart(Part);
	if (!M || M->GetBoneIndex(Bone) == INDEX_NONE) return false;
	OutLocation = M->GetBoneLocation(Bone, EBoneSpaces::WorldSpace);
	const FName Parent = M->GetParentBone(Bone);
	const FVector ParentLoc = Parent != NAME_None ? M->GetBoneLocation(Parent, EBoneSpaces::WorldSpace) : M->GetComponentLocation();
	// Outward = away from the parent joint (for arms: from the chest out along the arm).
	OutDir = (OutLocation - ParentLoc).GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
	if (Part == EBBBodyPart::Head || Part == EBBBodyPart::LegL || Part == EBBBodyPart::LegR)
	{
		OutDir = M->GetComponentTransform().TransformVectorNoScale(Part == EBBBodyPart::Head ? FVector::UpVector : -FVector::UpVector);
	}
	return true;
}

void UBBGoreComponent::HideBone(FName Bone)
{
	USkinnedMeshComponent* M = ResolveMesh();
	if (!M) return;
	if (UPoseableMeshComponent* P = Cast<UPoseableMeshComponent>(M))
	{
		// Poseable meshes don't honour hidden bones: collapse the bone (and so its children) instead.
		const int32 I = P->GetBoneIndex(Bone);
		if (P->BoneSpaceTransforms.IsValidIndex(I))
		{
			P->BoneSpaceTransforms[I].SetScale3D(FVector(0.001f));
			P->MarkRefreshTransformDirty();
		}
	}
	else
	{
		M->HideBoneByName(Bone, PBO_None);
	}
}

ABBSeveredLimb* UBBGoreComponent::SeverPart(EBBBodyPart Part, FVector Direction, float Force)
{
	if (Part >= EBBBodyPart::MAX || Part == EBBBodyPart::Torso || bGone[(int32)Part]) return nullptr;
	USkinnedMeshComponent* M = ResolveMesh();
	UWorld* World = GetWorld();
	if (!M || !World || !M->GetSkinnedAsset()) return nullptr;

	FVector Joint, Out;
	if (!GetJoint(Part, Joint, Out)) return nullptr;
	const float S = FMath::Max(M->GetComponentScale().X, 0.01f);   // the player's body is scaled up in a headset: every cm offset scales with it

	TArray<EBBBodyPart> Gone;
	BBBody::GetDistalParts(Part, Gone);

	// The flying piece: every lost part, posed exactly as it was on the body.
	FActorSpawnParameters SP;
	SP.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	SP.ObjectFlags |= RF_Transient;
	ABBSeveredLimb* Limb = World->SpawnActor<ABBSeveredLimb>(Joint, FRotator::ZeroRotator, SP);
	if (Limb)
	{
		Limb->Part = Part;
		const FReferenceSkeleton& Ref = M->GetSkinnedAsset()->GetRefSkeleton();
		// SM_Gore_<part> is the WHOLE lost limb from this joint down, closed at the cut (solid, flesh cross-section):
		// one piece, posed by the cut bone. (Fallback: one piece per lost part, for older assets.)
		TArray<EBBBodyPart> PieceParts;
		if (PieceMeshes.Contains(Part) && SolidPieces) PieceParts.Add(Part); else PieceParts = Gone;
		for (EBBBodyPart P : PieceParts)
		{
			const FName Bone = GetBoneForPart(P);
			const int32 BI = M->GetBoneIndex(Bone);
			TObjectPtr<UStaticMesh>* PieceMesh = PieceMeshes.Find(P);
			if (BI == INDEX_NONE || !PieceMesh || !*PieceMesh) continue;
			// Pieces are modelled in the body's rest pose with their pivot on the joint, so the world transform is
			// "undo the bone's rest rotation, then apply the bone's current world transform".
			const FTransform RefCS = FAnimationRuntime::GetComponentSpaceTransformRefPose(Ref, BI);
			FTransform PieceXf = FTransform(RefCS.GetRotation().Inverse()) * M->GetBoneTransform(BI);
			PieceXf.SetScale3D(M->GetComponentScale()); // bone transforms can carry the importer's unit scale
			Limb->AddPiece(*PieceMesh, PieceXf, nullptr, nullptr);
		}
		Limb->AddCap(SolidPieces ? nullptr : StumpCapMesh.Get(), Joint, -Out, CapScale(Part) * S);   // solid pieces are already closed
		const FVector Throw = Direction.GetSafeNormal() * Force + Out * Force * 0.3f + FVector(0, 0, Force * 0.35f);
		const bool bHand = Part == EBBBodyPart::HandL || Part == EBBBodyPart::HandR;
		Limb->Launch(Throw, FMath::VRand() * (bHand ? 150.f : 420.f));   // hands: a small flop, not a wild spin
		LastLimb = Limb;
	}

	for (EBBBodyPart P : Gone) bGone[(int32)P] = true;
	HideBone(GetBoneForPart(Part));

	// Stump cap stays on the body, attached to the parent bone so it moves with it.
	if (StumpCapMesh)
	{
		UStaticMeshComponent* Cap = NewObject<UStaticMeshComponent>(GetOwner());
		Cap->SetStaticMesh(StumpCapMesh);
		Cap->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Cap->SetMobility(EComponentMobility::Movable);
		FVector CapPos = Joint, CapDir = Out;
		if (Part == EBBBodyPart::LegL || Part == EBBBodyPart::LegR)
		{
			// Legs are cut horizontally under the pelvis: the cap faces straight down, centred on the leg (16 cm out from the joint).
			const FVector Side = FVector(Out.X, Out.Y, 0).GetSafeNormal();
			CapPos = Joint + Side * 16.f * S + FVector(0, 0, 3.f * S);
			CapDir = FVector(0, 0, -1);
		}
		else
		{
			// Hiding the bone pinches the skin into a funnel whose tip is the joint; sit the cap out at the funnel's mouth.
			CapPos = Joint + Out.GetSafeNormal() * CapOffset(Part) * S;
		}
		Cap->SetWorldTransform(FTransform(FRotationMatrix::MakeFromZ(CapDir).ToQuat(), CapPos, FVector(CapScale(Part) * S)));
		Cap->AttachToComponent(M, FAttachmentTransformRules::KeepWorldTransform, M->GetParentBone(GetBoneForPart(Part)));
		Cap->RegisterComponent();
	}

	// The big initial gush, then pulses from the stump.
	if (ABBGoreManager* G = ABBGoreManager::Get(World))
	{
		G->Spray(Joint, Out + FVector(0, 0, 0.3f), 320.f, 70, 35.f, 1.6f);
		G->Spray(Joint, Direction, 220.f, 30, 50.f, 1.2f);
	}
	Stumps.Add({ Part, 0.f, PulseInterval * 0.5f });
	return Limb;
}

void UBBGoreComponent::Burst(FVector Location, FVector Direction, float Amount)
{
	if (ABBGoreManager* G = ABBGoreManager::Get(GetWorld()))
	{
		const int32 N = FMath::Clamp(FMath::RoundToInt(Amount), 1, 80);
		G->Spray(Location, Direction, 260.f, N, 40.f, 1.2f);
		G->Spray(Location, -Direction + FVector(0, 0, 0.4f), 120.f, N / 3, 50.f, 1.f);
	}
}

void UBBGoreComponent::HandleSevered(EBBBodyPart Part, FVector Direction)
{
	SeverPart(Part, Direction);
}

void UBBGoreComponent::HandleHitFX(EBBBodyPart Part, FVector Point, FVector Direction, float Damage, EBBDamageKind Kind)
{
	const float K = Kind == EBBDamageKind::Blunt ? 0.15f : 0.8f;
	Burst(Point, Direction, Damage * K);
	AddWound(Part, Point, Direction, Damage, Kind);
}

void UBBGoreComponent::AddWound(EBBBodyPart Part, FVector Point, FVector Direction, float Damage, EBBDamageKind Kind)
{
	USkinnedMeshComponent* M = ResolveMesh();
	if (!M || !WoundDecalMaterial || Part >= EBBBodyPart::MAX || bGone[(int32)Part]) return;
	const FName Bone = GetBoneForPart(Part);
	const int32 BI = M->GetBoneIndex(Bone);
	if (BI == INDEX_NONE) return;

	// Surface normal: out from the part's hit capsule axis through the hit point.
	FVector N = -Direction.GetSafeNormal();
	if (const UBBHitboxComponent* HB = GetOwner()->FindComponentByClass<UBBHitboxComponent>())
		for (int32 i = 0; i < HB->Shapes.Num(); ++i)
		{
			FVector A, B;
			if (HB->Shapes[i].Part != Part || !HB->GetSegment(i, A, B)) continue;
			const FVector Out = Point - FMath::ClosestPointOnSegment(Point, A, B);
			if (!Out.IsNearlyZero()) N = Out.GetSafeNormal();
			break;
		}
	// Cut line on the skin: across the swing (the blade's edge drags along it).
	FVector Slash = FVector::CrossProduct(N, Direction.GetSafeNormal());
	if (Slash.IsNearlyZero()) Slash = FVector::CrossProduct(N, FVector::UpVector);
	if (Slash.IsNearlyZero()) Slash = FVector::CrossProduct(N, FVector::ForwardVector);
	Slash.Normalize();

	// Cut again near an old wound on the same part: that wound opens up instead of a new mark (cuts add up).
	const FTransform BoneXf = M->GetBoneTransform(BI);
	const FVector Local = BoneXf.InverseTransformPosition(Point);
	FWound* W = nullptr;
	for (FWound& Old : Wounds)
		if (Old.Part == Part && Old.Decal && FVector::Dist(Old.Local, Local) < 4.f) { W = &Old; break; }
	if (!W)
	{
		if (Wounds.Num() < MaxWounds)
		{
			UDecalComponent* D = NewObject<UDecalComponent>(GetOwner());
			D->SetDecalMaterial(UMaterialInstanceDynamic::Create(WoundDecalMaterial, this));
			D->SetFadeScreenSize(0.f);
			D->RegisterComponent();
			WoundDecals.Add(D);
			Wounds.AddDefaulted();
			W = &Wounds.Last();
			W->Decal = D;
		}
		else
		{
			W = &Wounds[NextWound++ % Wounds.Num()];
			W->Decal->DetachFromComponent(FDetachmentTransformRules::KeepWorldTransform);
			W->Damage = 0.f;
		}
		W->Part = Part;
		W->Local = Local;
		W->Decal->SetWorldLocationAndRotation(Point, FRotationMatrix::MakeFromXY(-N, Slash).ToQuat());
		W->Decal->AttachToComponent(M, FAttachmentTransformRules::KeepWorldTransform, Bone);
		if (UMaterialInstanceDynamic* MID = Cast<UMaterialInstanceDynamic>(W->Decal->GetDecalMaterial()))
		{
			const bool bRound = Kind == EBBDamageKind::Blunt || Kind == EBBDamageKind::Pierce;
			MID->SetScalarParameterValue(TEXT("Kind"), bRound ? 1.f : 0.f);
			MID->SetVectorParameterValue(TEXT("Color"), Kind == EBBDamageKind::Blunt ? FLinearColor(0.16f, 0.02f, 0.07f) : FLinearColor(0.32f, 0.012f, 0.01f));
		}
	}
	W->Damage += Damage;
	// Size grows with the damage this spot has taken (decal size = half extents: depth, along the cut, across it).
	const float D = W->Damage;
	const bool bRound = Kind == EBBDamageKind::Blunt || Kind == EBBDamageKind::Pierce;
	const float Long = bRound ? FMath::Clamp(1.5f + D * 0.08f, 1.5f, 6.f) : FMath::Clamp(2.5f + D * 0.22f, 2.5f, 11.f);
	const float Wide = bRound ? Long : FMath::Clamp(0.9f + D * 0.05f, 0.9f, 3.5f);
	W->Decal->DecalSize = FVector(4.f, Long, Wide);
	W->Decal->MarkRenderStateDirty();
}

void UBBGoreComponent::HandleVital(EBBVitalState NewState)
{
	if (NewState == EBBVitalState::Alive || bPooled) return;
	USkinnedMeshComponent* M = ResolveMesh();
	ABBGoreManager* G = ABBGoreManager::Get(GetWorld());
	if (!M || !G) return;
	FHitResult Hit;
	const FVector From = M->GetBoneLocation(GetBoneForPart(EBBBodyPart::Torso), EBoneSpaces::WorldSpace);
	FCollisionQueryParams Q(SCENE_QUERY_STAT(BBPool), false, GetOwner());
	if (GetWorld()->LineTraceSingleByChannel(Hit, From, From - FVector(0, 0, 400.f), ECC_WorldStatic, Q))
	{
		G->AddPool(Hit.ImpactPoint, Hit.ImpactNormal, 95.f, NewState == EBBVitalState::Dead ? 6.f : 25.f);
		bPooled = true;
	}
}

void UBBGoreComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	ABBGoreManager* G = ABBGoreManager::Get(GetWorld());
	if (!G) return;

	// Arterial pulses from stumps: strong at first, weaker each beat.
	for (int32 i = 0; i < Stumps.Num();)
	{
		FStump& S = Stumps[i];
		S.Age += DeltaTime;
		S.NextPulse -= DeltaTime;
		FVector Joint, Out;
		if (S.Age > PulseSeconds || !GetJoint(S.Part, Joint, Out)) { Stumps.RemoveAtSwap(i); continue; }
		const float Strength = FMath::Square(1.f - S.Age / PulseSeconds);
		if (S.NextPulse <= 0.f)
		{
			S.NextPulse += PulseInterval * FMath::FRandRange(0.9f, 1.15f);
			G->Spray(Joint, Out + FVector(0, 0, 0.15f), 140.f + 220.f * Strength, 4 + FMath::RoundToInt(16.f * Strength), 14.f, 1.3f);
		}
		DripAccum[(int32)S.Part] += 10.f * DeltaTime;   // steady dribble between beats
		if (DripAccum[(int32)S.Part] >= 1.f)
		{
			DripAccum[(int32)S.Part] -= 1.f;
			G->Spray(Joint, FVector(0, 0, -1), 20.f, 1, 60.f, 1.1f);
		}
		++i;
	}

	// Ordinary bleeding wounds drip under the part.
	if (Injury)
	{
		USkinnedMeshComponent* M = ResolveMesh();
		for (EBBBodyPart P : TEnumRange<EBBBodyPart>())
		{
			const FBBPartState& S = Injury->GetPart(P);
			if (S.Condition == EBBPartCondition::Severed || S.BleedRate <= 0.f || !M) continue;
			DripAccum[(int32)P] += S.BleedRate * DripsPerBleed * DeltaTime;
			if (DripAccum[(int32)P] >= 1.f)
			{
				DripAccum[(int32)P] -= 1.f;
				const FVector L = M->GetBoneLocation(GetBoneForPart(P), EBoneSpaces::WorldSpace) + FMath::VRand() * 4.f;
				G->Spray(L, FVector(0, 0, -1), 30.f, 1, 50.f, 1.f);
			}
		}
	}
}
