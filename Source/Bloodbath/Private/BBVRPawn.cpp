#include "BBVRPawn.h"
#include "BBHandLocomotionComponent.h"
#include "BBInjuryComponent.h"
#include "Camera/CameraComponent.h"
#include "Components/SphereComponent.h"
#include "MotionControllerComponent.h"
#include "Net/UnrealNetwork.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Kismet/KismetMaterialLibrary.h"
#include "Materials/MaterialParameterCollection.h"
#include "BBAvatarComponent.h"
#include "BBHitboxComponent.h"
#include "BBGoreComponent.h"
#include "GameFramework/WorldSettings.h"
#include "Components/PoseableMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Animation/AnimInstance.h"
#include "Engine/Engine.h"
#include "IXRTrackingSystem.h"
#include "IHeadMountedDisplay.h"
#include "StereoRendering.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"

ABBVRPawn::ABBVRPawn()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PostPhysics; // after locomotion moved the origin
	bReplicates = true;
	SetReplicatingMovement(false); // we replicate our own pose
	SetNetUpdateFrequency(30.f);
	AutoPossessPlayer = EAutoReceiveInput::Disabled;

	VROrigin = CreateDefaultSubobject<USceneComponent>(TEXT("VROrigin"));
	RootComponent = VROrigin;

	Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
	Camera->SetupAttachment(VROrigin);
	Camera->bLockToHmd = true; // the headset always owns the view

	LeftController = CreateDefaultSubobject<UMotionControllerComponent>(TEXT("LeftController"));
	LeftController->SetupAttachment(VROrigin);
	LeftController->SetTrackingMotionSource(FName("Left"));

	RightController = CreateDefaultSubobject<UMotionControllerComponent>(TEXT("RightController"));
	RightController->SetupAttachment(VROrigin);
	RightController->SetTrackingMotionSource(FName("Right"));

	HeadAnchor = CreateDefaultSubobject<USceneComponent>(TEXT("HeadAnchor"));
	HeadAnchor->SetupAttachment(VROrigin);
	HeadAnchor->SetUsingAbsoluteLocation(true);
	HeadAnchor->SetUsingAbsoluteRotation(true);

	auto MakeHand = [this](const TCHAR* Name)
	{
		USphereComponent* S = CreateDefaultSubobject<USphereComponent>(Name);
		S->SetupAttachment(VROrigin);
		S->SetUsingAbsoluteLocation(true);
		S->SetUsingAbsoluteRotation(true);
		S->InitSphereRadius(5.f);
		// Query-only: locomotion does its own sweeps; this is for grabbing and hit tests.
		S->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		S->SetCollisionObjectType(ECC_Pawn);
		S->SetCollisionResponseToAllChannels(ECR_Overlap);
		S->SetGenerateOverlapEvents(true);
		return S;
	};
	LeftHand = MakeHand(TEXT("LeftHand"));
	RightHand = MakeHand(TEXT("RightHand"));

	// Body: everyone sees it except its owner. Arms: only the owner sees them (same skeleton, follows the body's pose).
	Body = CreateDefaultSubobject<UPoseableMeshComponent>(TEXT("Body"));
	Body->SetupAttachment(VROrigin);
	Body->SetUsingAbsoluteLocation(true);
	Body->SetUsingAbsoluteRotation(true);
	Body->SetOwnerNoSee(true);
	Body->SetCollisionEnabled(ECollisionEnabled::NoCollision); // hits use the hitbox capsules
	Body->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones; // server hitboxes need bones
	Body->bCastHiddenShadow = true; // you still see your own shadow
	Body->SetBoundsScale(1.8f);

	FirstPersonArms = CreateDefaultSubobject<UPoseableMeshComponent>(TEXT("FirstPersonArms"));
	FirstPersonArms->SetupAttachment(VROrigin);
	FirstPersonArms->SetUsingAbsoluteLocation(true);
	FirstPersonArms->SetUsingAbsoluteRotation(true);
	FirstPersonArms->SetOnlyOwnerSee(true);
	FirstPersonArms->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	FirstPersonArms->SetCastShadow(false);
	// No physics asset: culling uses the mesh's fixed rest-pose bounds, which don't follow the pose. The rest arms
	// are a thin sideways strip, so posed arms (reaching forward/up) got culled from your own eyes. Grow the bounds
	// to cover arm's reach in every direction (one cheap mesh, owner only). The body gets a little for raised hands.
	FirstPersonArms->SetBoundsScale(6.f);

	DefaultHandL = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("DefaultHandL"));
	DefaultHandR = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("DefaultHandR"));
	for (USkeletalMeshComponent* H : { DefaultHandL.Get(), DefaultHandR.Get() })
	{
		H->SetupAttachment(VROrigin);
		H->SetUsingAbsoluteLocation(true);
		H->SetUsingAbsoluteRotation(true);
		H->SetOnlyOwnerSee(true);
		H->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		H->SetCastShadow(false);
		H->SetBoundsScale(4.f);
	}

	// Watch cosmetic: everyone sees it, you too (it's on your first-person arm).
	Watch = CreateDefaultSubobject<UPoseableMeshComponent>(TEXT("Watch"));
	Watch->SetupAttachment(VROrigin);
	Watch->SetUsingAbsoluteLocation(true);
	Watch->SetUsingAbsoluteRotation(true);
	Watch->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Watch->SetCastShadow(false);
	Watch->SetBoundsScale(6.f);   // rest-pose bounds don't follow the arm (see the arms above)
	WatchMesh = TSoftObjectPtr<USkeletalMesh>(FSoftObjectPath(TEXT("/Game/Bloodbath/Cosmetics/SK_Watch.SK_Watch")));

	BodyMesh = TSoftObjectPtr<USkeletalMesh>(FSoftObjectPath(TEXT("/Game/Bloodbath/Characters/Player/SK_Player.SK_Player")));
	ArmsMesh = TSoftObjectPtr<USkeletalMesh>(FSoftObjectPath(TEXT("/Game/Bloodbath/Characters/Player/SK_Player.SK_Player")));

	Avatar = CreateDefaultSubobject<UBBAvatarComponent>(TEXT("Avatar"));
	Hitboxes = CreateDefaultSubobject<UBBHitboxComponent>(TEXT("Hitboxes"));
	Gore = CreateDefaultSubobject<UBBGoreComponent>(TEXT("Gore"));   // you can cut your own limbs off

	Locomotion = CreateDefaultSubobject<UBBHandLocomotionComponent>(TEXT("Locomotion"));
	Injury = CreateDefaultSubobject<UBBInjuryComponent>(TEXT("Injury"));
	GrassTouchCollection = TSoftObjectPtr<UMaterialParameterCollection>(FSoftObjectPath(TEXT("/Game/Bloodbath/Environment/Materials/MPC_GrassTouch.MPC_GrassTouch")));
}

void ABBVRPawn::BeginPlay()
{
	Super::BeginPlay();
	Locomotion->Setup(Camera, LeftController, RightController, Injury);

	if (USkeletalMesh* BM = BodyMesh.LoadSynchronous()) Body->SetSkinnedAssetAndUpdate(BM);
	if (USkeletalMesh* AM = bShowFirstPersonArms ? ArmsMesh.LoadSynchronous() : nullptr)
	{
		FirstPersonArms->SetSkinnedAssetAndUpdate(AM);
		// Same skeleton, but map bones by name so any arms mesh works.
		const FReferenceSkeleton& RA = AM->GetRefSkeleton();
		ArmsToBody.SetNum(RA.GetNum());
		for (int32 i = 0; i < RA.GetNum(); ++i) ArmsToBody[i] = Body->GetBoneIndex(RA.GetBoneName(i));
	}
	if (USkeletalMesh* WM = bWearWatch ? WatchMesh.LoadSynchronous() : nullptr)
	{
		Watch->SetSkinnedAssetAndUpdate(WM);
		const FReferenceSkeleton& RW = WM->GetRefSkeleton();
		WatchToBody.SetNum(RW.GetNum());
		for (int32 i = 0; i < RW.GetNum(); ++i) WatchToBody[i] = Body->GetBoneIndex(RW.GetBoneName(i));
	}
	else
	{
		Watch->SetVisibility(false);
	}
	Gore->SetBodyMesh(Body);
	ApplyPlayerScale();
	Avatar->Setup(Body);
	Hitboxes->Setup(Body);
	Injury->OnPartSevered.AddDynamic(this, &ABBVRPawn::HandlePartSevered);

	if (IsLocallyControlled() && GEngine && GEngine->XRSystem.IsValid())
	{
		GEngine->XRSystem->SetTrackingOrigin(EHMDTrackingOrigin::LocalFloor); // root = the floor under the player
	}
	TargetPose = MakeLocalPose();
	ShownPose = TargetPose;
	UpdateAvatar();
}

void ABBVRPawn::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME_CONDITION(ABBVRPawn, RepPose, COND_SkipOwner);
}

FBBVRPose ABBVRPawn::MakeLocalPose() const
{
	FBBVRPose P;
	P.Origin = GetActorLocation();
	P.Head = Camera->GetComponentLocation();
	P.HeadRot = Camera->GetComponentRotation();
	const FBBLocoHand& L = Locomotion->GetHand(true);
	const FBBLocoHand& R = Locomotion->GetHand(false);
	P.LeftHand = L.bInitialised ? L.Position : LeftController->GetComponentLocation();
	P.RightHand = R.bInitialised ? R.Position : RightController->GetComponentLocation();
	P.LeftRot = LeftController->GetComponentRotation();
	P.RightRot = RightController->GetComponentRotation();
	ReadFingerInput(P);
	return P;
}

void ABBVRPawn::ApplyPose(const FBBVRPose& Pose, bool bSnap, float DeltaSeconds)
{
	const float A = bSnap ? 1.f : FMath::Clamp(DeltaSeconds * 15.f, 0.f, 1.f);
	auto LerpV = [A](const FVector& From, const FVector& To) { return FMath::Lerp(From, To, A); };
	auto LerpR = [A](const FRotator& From, const FRotator& To) { return FQuat::Slerp(From.Quaternion(), To.Quaternion(), A).Rotator(); };

	SetActorLocation(LerpV(GetActorLocation(), Pose.Origin));
	HeadAnchor->SetWorldLocationAndRotation(LerpV(HeadAnchor->GetComponentLocation(), Pose.Head), LerpR(HeadAnchor->GetComponentRotation(), Pose.HeadRot));
	LeftHand->SetWorldLocationAndRotation(LerpV(LeftHand->GetComponentLocation(), Pose.LeftHand), LerpR(LeftHand->GetComponentRotation(), Pose.LeftRot));
	RightHand->SetWorldLocationAndRotation(LerpV(RightHand->GetComponentLocation(), Pose.RightHand), LerpR(RightHand->GetComponentRotation(), Pose.RightRot));
}

void ABBVRPawn::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (IsLocallyControlled() && !IsDesktopMode() && GEngine && GEngine->XRSystem.IsValid())
	{
		// The origin must be the real floor, or the hands can't reach the ground. Re-assert it (the runtime may not be ready at BeginPlay).
		TrackingOriginCheck -= DeltaSeconds;
		if (TrackingOriginCheck <= 0.f)
		{
			TrackingOriginCheck = 1.f;
			if (GEngine->XRSystem->GetTrackingOrigin() != EHMDTrackingOrigin::LocalFloor)
				GEngine->XRSystem->SetTrackingOrigin(EHMDTrackingOrigin::LocalFloor);
		}
	}
	if (IsLocallyControlled() && IsDesktopMode()) TickDesktop(DeltaSeconds);
	else if (IsLocallyControlled()) ApplyStickInput(DeltaSeconds);

	if (IsLocallyControlled())
	{
		const FBBVRPose Pose = MakeLocalPose();
		ShownPose = Pose;
		// Local hands/head follow tracking + collision immediately.
		HeadAnchor->SetWorldLocationAndRotation(Pose.Head, Pose.HeadRot);
		LeftHand->SetWorldLocationAndRotation(Pose.LeftHand, Pose.LeftRot);
		RightHand->SetWorldLocationAndRotation(Pose.RightHand, Pose.RightRot);

		UpdateGrassTouch();

		if (HasAuthority())
		{
			RepPose = Pose; // listen-server host
		}
		else
		{
			PoseSendAccumulator += DeltaSeconds;
			if (PoseSendAccumulator >= 1.f / PoseSendRate)
			{
				PoseSendAccumulator = 0.f;
				ServerSendPose(Pose);
			}
		}
	}
	else if (!HasAuthority())
	{
		ApplyPose(TargetPose, false, DeltaSeconds); // smooth remote players
		ShownPose = TargetPose;
	}
	else
	{
		ShownPose = RepPose; // server copy of a remote client
	}
	UpdateAvatar();
}

void ABBVRPawn::UpdateAvatar()
{
	FBBAvatarInput In;
	In.Head = HeadAnchor->GetComponentTransform();
	In.LeftHand = LeftHand->GetComponentTransform();
	In.RightHand = RightHand->GetComponentTransform();
	In.LeftGrip = ShownPose.LeftGrip / 255.f;
	In.LeftTrigger = ShownPose.LeftTrigger / 255.f;
	In.RightGrip = ShownPose.RightGrip / 255.f;
	In.RightTrigger = ShownPose.RightTrigger / 255.f;
	Avatar->ApplyPose(In);
	CopyPoseToArms();
	UpdateDefaultHands();
	CopyPoseToWatch();
	Hitboxes->UpdateFromPose();
}

void ABBVRPawn::CopyPoseToArms()
{
	// Only the owner ever sees the arms: other machines skip the work.
	if (!IsLocallyControlled() || !FirstPersonArms->GetSkinnedAsset()) return;
	// Your own torso is drawn a little behind and below where it really is (the chest would otherwise sit right under
	// your eyes), while the arms keep reaching your real hands: the shoulders are moved back by the same amount.
	FTransform ArmsXf = Body->GetComponentTransform();
	const FVector Back = FRotator(0.f, Avatar->GetBodyYaw(), 0.f).RotateVector(FVector(-ChestBack, 0.f, -ChestDown)) * Body->GetComponentScale().X;
	ArmsXf.AddToTranslation(Back);
	FirstPersonArms->SetWorldTransform(ArmsXf);
	TArray<FTransform>& Dst = FirstPersonArms->BoneSpaceTransforms;
	const TArray<FTransform>& Src = Body->BoneSpaceTransforms;
	for (int32 i = 0; i < Dst.Num() && i < ArmsToBody.Num(); ++i)
		if (Src.IsValidIndex(ArmsToBody[i])) Dst[i] = Src[ArmsToBody[i]];
	if (USkeletalMesh* AM = Cast<USkeletalMesh>(FirstPersonArms->GetSkinnedAsset()))
	{
		const FReferenceSkeleton& Ref = AM->GetRefSkeleton();
		auto ComponentSpace = [&](int32 Bone)
		{
			FTransform CS = FTransform::Identity;
			TArray<int32> Chain;
			for (int32 B = Bone; B != INDEX_NONE; B = Ref.GetParentIndex(B)) Chain.Add(B);
			for (int32 k = Chain.Num() - 1; k >= 0; --k) CS = Dst[Chain[k]] * CS;
			return CS;
		};
		for (const TCHAR* Name : { TEXT("upperarm_l"), TEXT("upperarm_r") })
		{
			const int32 BI = Ref.FindBoneIndex(FName(Name));
			if (!Dst.IsValidIndex(BI)) continue;
			const int32 ParentBI = Ref.GetParentIndex(BI);
			if (ParentBI == INDEX_NONE) continue;
			const FVector ShiftCS = ArmsXf.InverseTransformVectorNoScale(-Back);   // put the shoulder back where it really is
			Dst[BI].AddToTranslation(ComponentSpace(ParentBI).InverseTransformVector(ShiftCS));
		}
	}
	// You see your own body (arms, hands, chest, legs) but never your head: it is collapsed here (no cap, no flesh:
	// the skin just ends, behind and below the camera).
	{
		const int32 HI = FirstPersonArms->GetBoneIndex(FName("head"));
		if (Dst.IsValidIndex(HI)) Dst[HI].SetScale3D(FVector(0.001f));
	}
	FirstPersonArms->MarkRefreshTransformDirty();
	FirstPersonArms->RefreshBoneTransforms();
	FirstPersonArms->FinalizeBoneTransform();   // push the pose to the renderer
	FirstPersonArms->MarkRenderTransformDirty();
}

static void SetAnimFloat(UAnimInstance* A, const TCHAR* Name, float V)
{
	if (!A) return;
	if (FFloatProperty* P = FindFProperty<FFloatProperty>(A->GetClass(), FName(Name))) P->SetPropertyValue_InContainer(A, V);
	else if (FDoubleProperty* D = FindFProperty<FDoubleProperty>(A->GetClass(), FName(Name))) D->SetPropertyValue_InContainer(A, V);
}

// The stock hand anim BP only ships right-hand animations; the left hand plays them through a Mirror switch.
static void SetAnimBool(UAnimInstance* A, const TCHAR* Name, bool V)
{
	if (!A) return;
	if (FBoolProperty* P = FindFProperty<FBoolProperty>(A->GetClass(), FName(Name))) P->SetPropertyValue_InContainer(A, V);
}

void ABBVRPawn::UpdateDefaultHands()
{
	if (!IsLocallyControlled()) return;
	for (int32 i = 0; i < 2; ++i)
	{
		USkeletalMeshComponent* H = i == 0 ? DefaultHandL.Get() : DefaultHandR.Get();
		if (!H || !H->GetSkeletalMeshAsset()) continue;
		const bool bLeft = i == 0;
		const FTransform T = (bLeft ? LeftHand : RightHand)->GetComponentTransform();
		H->SetWorldLocationAndRotation(T.GetLocation() + T.GetRotation().RotateVector(DefaultHandOffset), T.GetRotation() * DefaultHandRotation.Quaternion());
		const float Grip = (bLeft ? ShownPose.LeftGrip : ShownPose.RightGrip) / 255.f;
		const float Trig = (bLeft ? ShownPose.LeftTrigger : ShownPose.RightTrigger) / 255.f;
		UAnimInstance* A = H->GetAnimInstance();
		SetAnimBool(A, TEXT("Mirror"), bLeft);
		SetAnimBool(A, TEXT("bMirror"), bLeft);
		SetAnimFloat(A, TEXT("PoseAlphaGrasp"), Grip);
		SetAnimFloat(A, TEXT("PoseAlphaIndexCurl"), Trig);
	}
}

void ABBVRPawn::CopyPoseToWatch()
{
	if (!Watch->GetSkinnedAsset() || !Watch->IsVisible()) return;
	Watch->SetWorldTransform(Body->GetComponentTransform());
	TArray<FTransform>& Dst = Watch->BoneSpaceTransforms;
	const TArray<FTransform>& Src = Body->BoneSpaceTransforms;
	for (int32 i = 0; i < Dst.Num() && i < WatchToBody.Num(); ++i)
		if (Src.IsValidIndex(WatchToBody[i])) Dst[i] = Src[WatchToBody[i]];
	UBBAvatarComponent::ApplyWatchTime(Watch);   // the hands (bones the body doesn't have) show the real time
}

bool ABBVRPawn::ServerCheckHit(FVector Start, FVector End, float Radius, double Time, EBBBodyPart& OutPart, FVector& OutPoint) const
{
	if (!HasAuthority()) return false;
	const FBBHitboxHit H = Hitboxes->TraceAtTime(Start, End, Radius, Time);
	OutPart = H.Part; OutPoint = H.Point;
	return H.bHit;
}

void ABBVRPawn::HandlePartSevered(EBBBodyPart Part, FVector Direction)
{
	// The part is gone from the body: it can't be hit there any more (the severed limb is its own physics actor).
	Hitboxes->SetPartEnabled(Part, false);
	// The watch goes with the left forearm (it falls off with the severed limb's wrist: hidden here).
	if (Part == EBBBodyPart::UpperArmL || Part == EBBBodyPart::ForearmL) Watch->SetVisibility(false);
	if (Part == EBBBodyPart::UpperArmL) { Hitboxes->SetPartEnabled(EBBBodyPart::ForearmL, false); Hitboxes->SetPartEnabled(EBBBodyPart::HandL, false); }
	if (Part == EBBBodyPart::ForearmL) Hitboxes->SetPartEnabled(EBBBodyPart::HandL, false);
	if (Part == EBBBodyPart::UpperArmR) { Hitboxes->SetPartEnabled(EBBBodyPart::ForearmR, false); Hitboxes->SetPartEnabled(EBBBodyPart::HandR, false); }
	if (Part == EBBBodyPart::ForearmR) Hitboxes->SetPartEnabled(EBBBodyPart::HandR, false);
}

void ABBVRPawn::ApplyPlayerScale()
{
	// Only headset games scale the player (the desktop test pawn and the automated tests keep life size).
	if (!GEngine || !GEngine->XRSystem.IsValid() || !GEngine->XRSystem->GetHMDDevice() || !GEngine->XRSystem->GetHMDDevice()->IsHMDEnabled()) return;
	const float S = FMath::Max(PlayerScale, 0.1f);
	if (FMath::IsNearlyEqual(S, 1.f)) return;
	for (USceneComponent* C : { (USceneComponent*)Body.Get(), (USceneComponent*)FirstPersonArms.Get(), (USceneComponent*)Watch.Get() })
		if (C) C->SetWorldScale3D(FVector(S));
	if (IsLocallyControlled())
	{
		// The headset's tracked movement is multiplied by this: a bigger player in the same world.
		if (AWorldSettings* WS = GetWorld() ? GetWorld()->GetWorldSettings() : nullptr) WS->WorldToMeters = 100.f * S;
		StickSpeed *= S;
		Locomotion->ScaleTuning(S);
	}
}

void ABBVRPawn::ApplyStickInput(float Dt)
{
	const APlayerController* PC = Cast<APlayerController>(GetController());
	if (!PC || !bStickLocomotion) { Locomotion->SetStickVelocity(FVector::ZeroVector); return; }
	auto Axis = [PC](std::initializer_list<FKey> Keys)
	{
		float V = 0.f;
		for (const FKey& K : Keys) { const float A = PC->GetInputAnalogKeyState(K); if (FMath::Abs(A) > FMath::Abs(V)) V = A; }
		return V;
	};
	const float MX = Axis({ EKeys::OculusTouch_Left_Thumbstick_X, FKey(TEXT("MotionController_Left_Thumbstick_X")), EKeys::ValveIndex_Left_Thumbstick_X, EKeys::Vive_Left_Trackpad_X });
	const float MY = Axis({ EKeys::OculusTouch_Left_Thumbstick_Y, FKey(TEXT("MotionController_Left_Thumbstick_Y")), EKeys::ValveIndex_Left_Thumbstick_Y, EKeys::Vive_Left_Trackpad_Y });
	const float TX = Axis({ EKeys::OculusTouch_Right_Thumbstick_X, FKey(TEXT("MotionController_Right_Thumbstick_X")), EKeys::ValveIndex_Right_Thumbstick_X, EKeys::Vive_Right_Trackpad_X });
	const FVector2D Move(FMath::Abs(MX) > 0.15f ? MX : 0.f, FMath::Abs(MY) > 0.15f ? MY : 0.f);
	// Walk relative to where the head faces.
	FRotator Yaw(0.f, Camera->GetComponentRotation().Yaw, 0.f);
	const FVector Dir = Yaw.RotateVector(FVector(Move.Y, Move.X, 0.f));
	Locomotion->SetStickVelocity(Dir.GetClampedToMaxSize(1.f) * StickSpeed);
	if (FMath::Abs(TX) > 0.3f)   // smooth turn about the head, so you don't swing away from where you stand
	{
		const FVector Pivot = Camera->GetComponentLocation();
		const FQuat Q(FVector::UpVector, FMath::DegreesToRadians(TX * StickTurnSpeed * Dt));
		AddActorWorldRotation(Q);
		const FVector Off = GetActorLocation() - Pivot;
		SetActorLocation(Pivot + Q.RotateVector(Off));
	}
}

void ABBVRPawn::ReadFingerInput(FBBVRPose& Pose) const
{
	const APlayerController* PC = Cast<APlayerController>(GetController());
	if (!PC) return;
	auto Max = [PC](std::initializer_list<FKey> Keys)
	{
		float V = 0.f;
		for (const FKey& K : Keys) V = FMath::Max(V, PC->GetInputAnalogKeyState(K));
		return uint8(FMath::Clamp(V, 0.f, 1.f) * 255.f);
	};
	Pose.LeftGrip = Max({ EKeys::OculusTouch_Left_Grip_Axis, EKeys::ValveIndex_Left_Grip_Axis, EKeys::MixedReality_Left_Grip_Click, EKeys::Vive_Left_Grip_Click });
	Pose.LeftTrigger = Max({ EKeys::OculusTouch_Left_Trigger_Axis, EKeys::ValveIndex_Left_Trigger_Axis, EKeys::MixedReality_Left_Trigger_Axis, EKeys::Vive_Left_Trigger_Axis });
	Pose.RightGrip = Max({ EKeys::OculusTouch_Right_Grip_Axis, EKeys::ValveIndex_Right_Grip_Axis, EKeys::MixedReality_Right_Grip_Click, EKeys::Vive_Right_Grip_Click });
	Pose.RightTrigger = Max({ EKeys::OculusTouch_Right_Trigger_Axis, EKeys::ValveIndex_Right_Trigger_Axis, EKeys::MixedReality_Right_Trigger_Axis, EKeys::Vive_Right_Trigger_Axis });
	if (IsDesktopMode())
	{
		// Desktop test: left mouse = right-hand fist, right mouse = left-hand fist, F = point with both.
		const bool bL = PC->IsInputKeyDown(EKeys::RightMouseButton), bR = PC->IsInputKeyDown(EKeys::LeftMouseButton), bF = PC->IsInputKeyDown(EKeys::F);
		if (bL) Pose.LeftGrip = Pose.LeftTrigger = 255;
		if (bR) Pose.RightGrip = Pose.RightTrigger = 255;
		if (bF) { Pose.LeftGrip = Pose.RightGrip = 255; }
	}
}

bool ABBVRPawn::IsDesktopMode() const
{
	if (!bAllowDesktopMode) return false;
	return !(GEngine && GEngine->StereoRenderingDevice.IsValid() && GEngine->StereoRenderingDevice->IsStereoEnabled());
}

void ABBVRPawn::TickDesktop(float DeltaSeconds)
{
	APlayerController* PC = Cast<APlayerController>(GetController());
	if (!PC) return;
	float DX = 0.f, DY = 0.f;
	PC->GetInputMouseDelta(DX, DY);
	DesktopYaw += DX * 2.f;
	DesktopPitch = FMath::Clamp(DesktopPitch + DY * 2.f, -80.f, 80.f);
	if (PC->IsInputKeyDown(EKeys::Left)) DesktopYaw -= 120.f * DeltaSeconds;
	if (PC->IsInputKeyDown(EKeys::Right)) DesktopYaw += 120.f * DeltaSeconds;

	// "Headset": eye height above the floor (the actor root).
	const FRotator View(DesktopPitch, DesktopYaw, 0.f);
	Camera->SetRelativeLocationAndRotation(FVector(0, 0, DesktopEyeHeight), View);

	// "Controllers": hands held forward at chest height. W = run (hands stroke the ground and pull back, like
	// Gorilla Tag running), Space = jump (both hands slam down and release). Real locomotion moves the body.
	const FRotator Yaw(0.f, DesktopYaw, 0.f);
	const FVector Fwd = Yaw.Vector(), Right = FRotationMatrix(Yaw).GetUnitAxis(EAxis::Y);
	FVector L = FVector(0, 0, DesktopEyeHeight - 30.f) + Fwd * 45.f - Right * 24.f;
	FVector R = FVector(0, 0, DesktopEyeHeight - 30.f) + Fwd * 45.f + Right * 24.f;
	if (PC->IsInputKeyDown(EKeys::W))
	{
		DesktopPhase += DeltaSeconds * 6.f;
		auto Stroke = [&](float Ph)
		{
			// Heights are above the floor (the actor root). While Sin > 0 the hand is pressed on the floor and sweeps
			// backward (Cos falls), pulling the body forward; otherwise it is lifted and swings forward.
			const float S = FMath::Sin(Ph), C = FMath::Cos(Ph);
			return FVector(0, 0, S > 0.f ? -6.f : 55.f) + Fwd * (40.f * C + 15.f);
		};
		L = Stroke(DesktopPhase) - Right * 22.f;
		R = Stroke(DesktopPhase + PI) + Right * 22.f;
	}
	if (PC->WasInputKeyJustPressed(EKeys::SpaceBar)) DesktopJump = 0.f;
	if (DesktopJump >= 0.f)
	{
		DesktopJump += DeltaSeconds;
		const float T = DesktopJump;
		// Hands down to the floor, keep pushing "through" it (the body is pushed up), then let go: a jump.
		const float Chest = DesktopEyeHeight - 40.f;
		const float Z = T < 0.12f ? FMath::Lerp(Chest, -6.f, T / 0.12f) : T < 0.30f ? FMath::Lerp(-6.f, -70.f, (T - 0.12f) / 0.18f) : Chest;
		L.Z = R.Z = Z;
		if (T > 0.6f) DesktopJump = -1.f;
	}
	LeftController->SetRelativeLocationAndRotation(L, FRotator(-20.f, DesktopYaw, 0.f));
	RightController->SetRelativeLocationAndRotation(R, FRotator(-20.f, DesktopYaw, 0.f));
}

void ABBVRPawn::ServerSendPose_Implementation(const FBBVRPose& InPose)
{
	FBBVRPose Pose = InPose;
	const double Now = GetWorld()->GetTimeSeconds();

	if (bHasServerPose)
	{
		// Reject impossible movement (speed hacks, teleports): correct the client instead.
		const float Dt = FMath::Max(float(Now - LastServerPoseTime), 1.f / 120.f);
		const float Moved = FVector::Dist(FVector(Pose.Origin), FVector(RepPose.Origin));
		if (Moved > MaxAcceptedSpeed * Dt + 30.f)
		{
			ClientCorrect(RepPose.Origin);
			return;
		}
	}

	// Hands can't be further from the head than an arm can reach.
	auto ClampHand = [&](FVector_NetQuantize10& Hand)
	{
		const FVector Off = FVector(Hand) - FVector(Pose.Head);
		if (Off.SizeSquared() > FMath::Square(MaxArmReach)) Hand = FVector(Pose.Head) + Off.GetClampedToMaxSize(MaxArmReach);
	};
	ClampHand(Pose.LeftHand);
	ClampHand(Pose.RightHand);

	LastServerPoseTime = Now;
	bHasServerPose = true;
	RepPose = Pose;
	ApplyPose(Pose, true, 0.f); // server copy is exact: hit detection runs against it
}

void ABBVRPawn::ClientCorrect_Implementation(FVector Origin)
{
	SetActorLocation(Origin);
	Locomotion->ResetState();
}

void ABBVRPawn::ServerTeleport(FVector NewOrigin)
{
	if (!HasAuthority()) return;
	SetActorLocation(NewOrigin);
	RepPose.Origin = NewOrigin;
	bHasServerPose = false; // don't flag the jump as cheating
	if (!IsLocallyControlled()) ClientCorrect(NewOrigin);
	else Locomotion->ResetState();
}

void ABBVRPawn::OnRep_Pose()
{
	const bool bFirst = TargetPose.Origin.IsZero();
	TargetPose = RepPose;
	if (bFirst) ApplyPose(TargetPose, true, 0.f);
}

void ABBVRPawn::UpdateGrassTouch()
{
	if (!LoadedGrassTouch)
	{
		if (GrassTouchCollection.IsNull()) return;
		LoadedGrassTouch = GrassTouchCollection.LoadSynchronous();
		if (!LoadedGrassTouch) return;
	}
	// Every player's hands and body bend the grass on this machine: gather the nearest 8 touch points.
	struct FTouch { FVector P; float Radius; float DistSq; };
	TArray<FTouch, TInlineAllocator<64>> Touches;
	const FVector Eye = Camera->GetComponentLocation();
	for (TActorIterator<ABBVRPawn> It(GetWorld()); It; ++It)
	{
		const ABBVRPawn* P = *It;
		if (FVector::DistSquared(P->HeadAnchor->GetComponentLocation(), Eye) > FMath::Square(4000.f)) continue;
		const FVector Chest = P->HeadAnchor->GetComponentLocation() - FVector(0, 0, 70.f);
		const FVector Pts[3] = { P->LeftHand->GetComponentLocation(), P->RightHand->GetComponentLocation(), Chest };
		const float Radii[3] = { 35.f, 35.f, 60.f };
		for (int32 i = 0; i < 3; ++i) Touches.Add({ Pts[i], Radii[i], float(FVector::DistSquared(Pts[i], Eye)) });
	}
	Touches.Sort([](const FTouch& A, const FTouch& B) { return A.DistSq < B.DistSq; });
	static const FName Names[8] = { "T0", "T1", "T2", "T3", "T4", "T5", "T6", "T7" };
	for (int32 i = 0; i < 8; ++i)
	{
		const FLinearColor V = i < Touches.Num()
			? FLinearColor(Touches[i].P.X, Touches[i].P.Y, Touches[i].P.Z, Touches[i].Radius)
			: FLinearColor(0.f, 0.f, -1.0e6f, 0.f);
		UKismetMaterialLibrary::SetVectorParameterValue(this, LoadedGrassTouch, Names[i], V);
	}
}
