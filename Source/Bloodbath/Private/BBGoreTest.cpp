#include "BBGoreTest.h"
#include "BBPuppet.h"
#include "BBHitboxComponent.h"
#include "BBInjuryComponent.h"
#include "BBSeveredLimb.h"
#include "BBGoreManager.h"
#include "BBVRPawn.h"
#include "BBPlaytest.h"
#include "Components/SphereComponent.h"
#include "IXRTrackingSystem.h"
#include "IHeadMountedDisplay.h"
#include "Camera/CameraComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UObject/ConstructorHelpers.h"
#include "HAL/IConsoleManager.h"

// ============================================================ Blade

ABBGoreTestBlade::ABBGoreTestBlade()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PostUpdateWork; // after the pawn moved it this frame

	Grip = CreateDefaultSubobject<USceneComponent>(TEXT("Grip"));
	RootComponent = Grip;
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cyl(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	auto Part = [&](const TCHAR* Name, UStaticMesh* Mesh)
	{
		UStaticMeshComponent* C = CreateDefaultSubobject<UStaticMeshComponent>(Name);
		C->SetupAttachment(Grip);
		C->SetStaticMesh(Mesh);
		// Query-only so the mouse can pick it; it never pushes anything (hits go through the hitbox sweep).
		C->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		C->SetCollisionResponseToAllChannels(ECR_Ignore);
		C->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
		// Object-type queries ignore responses: keep the sword out of the types the locomotion sweeps hit, or a held
		// sword pushes the player around (it launched them into the air).
		C->SetCollisionObjectType(ECC_Destructible);
		return C;
	};
	Blade = Part(TEXT("Blade"), Cube.Object);
	Guard = Part(TEXT("Guard"), Cube.Object);
	Handle = Part(TEXT("Handle"), Cyl.Object);
}

void ABBGoreTestBlade::BeginPlay()
{
	Super::BeginPlay();
	// Basic shapes are 100 cm: scale to a sword. Grip (root) = top of the handle; blade points up (+Z).
	Blade->SetRelativeScale3D(BladeSize / 100.f);
	Blade->SetRelativeLocation(FVector(0, 0, 4.f + BladeSize.Z * 0.5f));
	Guard->SetRelativeScale3D(FVector(0.22f, 0.04f, 0.04f));
	Guard->SetRelativeLocation(FVector(0, 0, 2.f));
	Handle->SetRelativeScale3D(FVector(0.035f, 0.035f, 0.22f));
	Handle->SetRelativeLocation(FVector(0, 0, -11.f));
	if (UMaterialInterface* Base = Blade->GetMaterial(0))
	{
		auto Tint = [Base, this](UStaticMeshComponent* C, FLinearColor Col)
		{
			UMaterialInstanceDynamic* M = UMaterialInstanceDynamic::Create(Base, this);
			M->SetVectorParameterValue(TEXT("Color"), Col);
			C->SetMaterial(0, M);
		};
		Tint(Blade, FLinearColor(0.75f, 0.77f, 0.8f));
		Tint(Guard, FLinearColor(0.25f, 0.22f, 0.18f));
		Tint(Handle, FLinearColor(0.18f, 0.09f, 0.04f));
	}
}

void ABBGoreTestBlade::SamplePoints(FVector Out[NumSamples]) const
{
	// Along the blade's centre line, base to tip (the tip sample is the one that stabs).
	const FTransform X = Grip->GetComponentTransform();
	for (int32 i = 0; i < NumSamples; ++i)
	{
		const float T = float(i) / (NumSamples - 1);
		Out[i] = X.TransformPosition(FVector(0, 0, 6.f + T * (BladeSize.Z - 2.f)));
	}
}

void ABBGoreTestBlade::UpdateVRGrab(float Dt)
{
	APlayerController* PC = GetWorld()->GetFirstPlayerController();
	ABBVRPawn* Pawn = PC ? Cast<ABBVRPawn>(PC->GetPawn()) : nullptr;
	if (!Pawn) return;
	const FVector Hands[2] = { Pawn->GetHandCollider(true)->GetComponentLocation(), Pawn->GetHandCollider(false)->GetComponentLocation() };
	const FQuat Rots[2] = { Pawn->GetHandCollider(true)->GetComponentQuat(), Pawn->GetHandCollider(false)->GetComponentQuat() };
	if (HeldBy == -1)
	{
		for (int32 i = 0; i < 2; ++i)   // 0 = left, 1 = right
			if (Pawn->GetGrip(i == 0) > 0.6f && FVector::Dist(Hands[i], GetActorLocation()) < GrabRadius) { HeldBy = i; break; }
	}
	if (HeldBy != -1)
	{
		if (Pawn->GetGrip(HeldBy == 0) < 0.25f) { HeldBy = -1; LooseTime = 0.f; }
		else
		{
			const FQuat R = Rots[HeldBy];   // blade points where the hand points
			SetActorLocationAndRotation(Hands[HeldBy], FRotationMatrix::MakeFromZX(R.GetForwardVector(), R.GetRightVector()).ToQuat());
			return;
		}
	}
	// Loose: fall until something is under it, and go back to the start a few seconds after being dropped.
	LooseTime += Dt;
	if (LooseTime > ReturnAfter) { SetActorLocationAndRotation(HomeLoc, HomeRot); LooseTime = 0.f; bHavePrev = false; return; }
	FHitResult Hit;
	const FVector A = GetActorLocation();
	FCollisionQueryParams Q; Q.AddIgnoredActor(this);
	if (!GetWorld()->LineTraceSingleByChannel(Hit, A, A - FVector(0, 0, 6.f + 400.f * Dt), ECC_Visibility, Q)) SetActorLocation(A - FVector(0, 0, 400.f * Dt));
}

void ABBGoreTestBlade::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (bVRMode) UpdateVRGrab(DeltaSeconds);
	FVector Now[NumSamples];
	SamplePoints(Now);
	if (!bHavePrev || DeltaSeconds <= KINDA_SMALL_NUMBER)
	{
		FMemory::Memcpy(PrevSamples, Now, sizeof(Now));
		bHavePrev = true;
		return;
	}

	const FVector Edge = Grip->GetForwardVector();     // X: the cutting edges face +-X
	const FVector Flat = Grip->GetRightVector();       // Y: the flat of the blade
	const FVector Along = Grip->GetUpVector();         // Z: base -> tip
	const double Time = GetWorld()->GetTimeSeconds();

	auto Process = [&](AActor* P, UBBHitboxComponent* HB, UBBInjuryComponent* Inj, bool bSelf)
	{
		if (!HB || !Inj) return;
		// Of all blade samples that touch, use the fastest: the tip outruns the base, and the base sample (checked
		// first before) gave slow, weak hits or none at all.
		int32 Best = INDEX_NONE; float BestSpeed = 0.f; FBBHitboxHit BestHit;
		for (int32 i = 0; i < NumSamples; ++i)
		{
			const float Speed = (Now[i] - PrevSamples[i]).Size() / DeltaSeconds;
			if (Speed < MinHitSpeed || Speed <= BestSpeed || Speed > TeleportSpeed) continue;   // a reset/jump isn't a swing
			const FBBHitboxHit H = HB->TraceAtTime(PrevSamples[i], Now[i], BladeSize.X * 0.5f);
			if (!H.bHit) continue;
			// Your own hands hold the sword: only arms, legs, torso and head can be cut off yourself.
			if (bSelf && (H.Part == EBBBodyPart::HandL || H.Part == EBBBodyPart::HandR)) continue;
			Best = i; BestSpeed = Speed; BestHit = H;
		}
		if (Best == INDEX_NONE) return;
		const FBBHitboxHit& H = BestHit;
		const TPair<TWeakObjectPtr<AActor>, uint8> Key(P, uint8(H.Part));
		if (const double* T = LastHitTime.Find(Key)) if (Time - *T < PartCooldown) return;
		LastHitTime.Add(Key, Time);

		const FVector Dir = (Now[Best] - PrevSamples[Best]).GetSafeNormal();
		const float A = FMath::Abs(FVector::DotProduct(Dir, Along));
		const float F = FMath::Abs(FVector::DotProduct(Dir, Flat));
		const EBBDamageKind Kind = (Best == NumSamples - 1 && A > 0.7f) ? EBBDamageKind::Pierce
			: F > 0.75f ? EBBDamageKind::Blunt : EBBDamageKind::Sharp;
		const float UseSpeed = FMath::Min(BestSpeed * SwingSpeedScale, MaxHitSpeed);
		FBBHit Hit;
		Hit.AlongBone = H.AlongBone;
		Hit.Part = H.Part; Hit.Kind = Kind; Hit.ImpactSpeed = UseSpeed; Hit.Severity = 1.f;
		Hit.ImpactPoint = H.Point; Hit.ImpactDirection = Dir; Hit.Instigator = nullptr;
		const bool bLanded = Inj->ApplyHit(Hit);
		const UEnum* PartEnum = StaticEnum<EBBBodyPart>();
		const UEnum* KindEnum = StaticEnum<EBBDamageKind>();
		LastHitText = FString::Printf(TEXT("%s%s  %s  %.0f cm/s  %s"), bSelf ? TEXT("YOU: ") : TEXT(""),
			*PartEnum->GetDisplayNameTextByValue((int64)H.Part).ToString(), *KindEnum->GetDisplayNameTextByValue((int64)Kind).ToString(),
			UseSpeed, bLanded ? ((Inj->IsSevered(H.Part) || (BBBody::ChildPart(H.Part) != EBBBodyPart::MAX && Inj->IsSevered(BBBody::ChildPart(H.Part)))) ? TEXT("-> SEVERED") : TEXT("-> wounded")) : TEXT("(no effect)"));
		UE_LOG(LogTemp, Log, TEXT("BBHIT %s sample=%d raw=%.0f used=%.0f along=%.2f flat=%.2f bone=%.2f integrity=%.0f"), *LastHitText,
			Best, BestSpeed, UseSpeed, A, F, H.AlongBone, Inj->GetPart(H.Part).Integrity);
	};
	for (TActorIterator<ABBPuppet> It(GetWorld()); It; ++It)
		Process(*It, (*It)->GetHitboxes(), (*It)->GetInjury(), false);
	if (bVRMode)   // in the headset you can cut yourself too
		for (TActorIterator<ABBVRPawn> It(GetWorld()); It; ++It)
			Process(*It, (*It)->GetHitboxes(), (*It)->GetInjury(), true);
	FMemory::Memcpy(PrevSamples, Now, sizeof(Now));
	(void)Edge;
}

// ============================================================ Pawn

ABBGoreTestPawn::ABBGoreTestPawn()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PrePhysics;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
	Camera->SetupAttachment(RootComponent);
	Camera->SetFieldOfView(80.f);
	AutoPossessPlayer = EAutoReceiveInput::Disabled;
}

void ABBGoreTestPawn::BeginPlay()
{
	Super::BeginPlay();
	SetActorLocation(FVector(-40.f, 0.f, 150.f));
	if (APlayerController* PC = Cast<APlayerController>(GetController()))
	{
		PC->bShowMouseCursor = true;
		PC->bEnableClickEvents = false;
		FInputModeGameAndUI Mode;
		Mode.SetHideCursorDuringCapture(false);
		Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
		PC->SetInputMode(Mode);
	}
}

void ABBGoreTestPawn::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	APlayerController* PC = Cast<APlayerController>(GetController());
	if (!PC) return;
	PC->bShowMouseCursor = true;
	ABBGoreTestGameMode* GM = GetWorld()->GetAuthGameMode<ABBGoreTestGameMode>();

	// Look (hold right mouse) and move (WASD, Space/Ctrl up/down).
	if (PC->IsInputKeyDown(EKeys::RightMouseButton))
	{
		float DX = 0.f, DY = 0.f;
		PC->GetInputMouseDelta(DX, DY);
		Yaw += DX * 2.5f;
		Pitch = FMath::Clamp(Pitch + DY * 2.5f, -85.f, 85.f);
	}
	SetActorRotation(FRotator(Pitch, Yaw, 0.f));
	FVector Move = FVector::ZeroVector;
	if (PC->IsInputKeyDown(EKeys::W)) Move += GetActorForwardVector();
	if (PC->IsInputKeyDown(EKeys::S)) Move -= GetActorForwardVector();
	if (PC->IsInputKeyDown(EKeys::D)) Move += GetActorRightVector();
	if (PC->IsInputKeyDown(EKeys::A)) Move -= GetActorRightVector();
	if (PC->IsInputKeyDown(EKeys::SpaceBar)) Move += FVector::UpVector;
	if (PC->IsInputKeyDown(EKeys::LeftControl)) Move -= FVector::UpVector;
	AddActorWorldOffset(Move.GetSafeNormal() * 250.f * DeltaSeconds);

	if (GM && PC->WasInputKeyJustPressed(EKeys::R)) { Held = nullptr; GM->ResetDummy(); }
	if (GM && PC->WasInputKeyJustPressed(EKeys::T)) { Held = nullptr; GM->ResetBlade(); }
	if (PC->WasInputKeyJustPressed(EKeys::H))
	{
		bShowHitboxes = !bShowHitboxes;
		if (IConsoleVariable* V = IConsoleManager::Get().FindConsoleVariable(TEXT("bb.ShowHitboxes"))) V->Set(bShowHitboxes ? 1 : 0);
	}

	// Cursor ray.
	FVector RayO, RayD;
	const bool bRay = PC->DeprojectMousePositionToWorld(RayO, RayD);

	// Grab: left mouse on the blade.
	if (bRay && PC->WasInputKeyJustPressed(EKeys::LeftMouseButton))
	{
		FHitResult Hit;
		FCollisionQueryParams Q(SCENE_QUERY_STAT(BBGoreTestPick), true);
		if (GetWorld()->LineTraceSingleByChannel(Hit, RayO, RayO + RayD * 5000.f, ECC_Visibility, Q) && Hit.GetActor()
			&& Hit.GetActor()->IsA<ABBGoreTestBlade>())
		{
			Held = Hit.GetActor();
			GrabDepth = FVector::Dist(RayO, Hit.ImpactPoint);
			GrabOffset = Held->GetActorLocation() - Hit.ImpactPoint;
		}
	}
	if (!PC->IsInputKeyDown(EKeys::LeftMouseButton)) Held = nullptr;

	AActor* Blade = GM ? (AActor*)GM->GetBlade() : nullptr;
	AActor* Target = Held.IsValid() ? Held.Get() : Blade;
	if (Target)
	{
		// Turn: wheel tilts it (about the camera's right axis), Q/E roll it (about the view direction).
		const FVector CamFwd = Camera->GetForwardVector(), CamRight = Camera->GetRightVector();
		float Tilt = 0.f, Roll = 0.f, Push = 0.f;
		const bool bShift = PC->IsInputKeyDown(EKeys::LeftShift) || PC->IsInputKeyDown(EKeys::RightShift);
		if (PC->WasInputKeyJustPressed(EKeys::MouseScrollUp)) (bShift ? Push : Tilt) += bShift ? 15.f : 15.f;
		if (PC->WasInputKeyJustPressed(EKeys::MouseScrollDown)) (bShift ? Push : Tilt) -= 15.f;
		if (Push != 0.f)
		{
			// Shift + wheel: push the sword away from you / pull it closer (depth).
			if (Held.IsValid()) GrabDepth = FMath::Max(30.f, GrabDepth + Push);
			else Target->AddActorWorldOffset(CamFwd * Push);
		}
		if (PC->IsInputKeyDown(EKeys::Q)) Roll -= 150.f * DeltaSeconds;
		if (PC->IsInputKeyDown(EKeys::E)) Roll += 150.f * DeltaSeconds;
		if (Tilt != 0.f || Roll != 0.f)
		{
			const FQuat Turn = FQuat(CamRight, FMath::DegreesToRadians(Tilt)) * FQuat(CamFwd, FMath::DegreesToRadians(Roll));
			// Turn about the grabbed point when held, so the blade doesn't jump away from the cursor.
			const FVector Pivot = Held.IsValid() ? Target->GetActorLocation() - GrabOffset : Target->GetActorLocation();
			const FVector NewLoc = Pivot + Turn.RotateVector(Target->GetActorLocation() - Pivot);
			Target->SetActorLocationAndRotation(NewLoc, Turn * Target->GetActorQuat());
			GrabOffset = Turn.RotateVector(GrabOffset);
		}
	}
	if (Held.IsValid() && bRay)
	{
		// Drag: the grabbed point follows the cursor at the depth it was grabbed (direct, so swings are fast).
		Held->SetActorLocation(RayO + RayD * GrabDepth + GrabOffset);
	}

	// Help + last hit.
	if (GEngine)
	{
		GEngine->AddOnScreenDebugMessage(10, 0.f, FColor::White,
			TEXT("GORE TEST   Left mouse on the sword: grab + drag (swing fast to cut)   Wheel: tilt   Shift+wheel: nearer/further   Q/E: roll   Right mouse: look   WASD: move   R: new dummy   T: reset sword   H: hitboxes"));
		if (GM && GM->GetBlade() && !GM->GetBlade()->LastHitText.IsEmpty())
			GEngine->AddOnScreenDebugMessage(11, 0.f, FColor(255, 120, 90), TEXT("Last hit: ") + GM->GetBlade()->LastHitText);
		if (GM && GM->GetDummy())
		{
			const UBBInjuryComponent* I = GM->GetDummy()->GetInjury();
			const UEnum* VE = StaticEnum<EBBVitalState>();
			GEngine->AddOnScreenDebugMessage(12, 0.f, FColor(200, 200, 200), FString::Printf(TEXT("Dummy: %s   blood %.0f%%"),
				*VE->GetDisplayNameTextByValue((int64)I->GetVitalState()).ToString(), I->GetBloodVolume() * 100.f));
		}
	}
}

// ============================================================ Game mode

static TAutoConsoleVariable<int32> CVarGoreTestVR(TEXT("bb.GoreTestVR"), 0, TEXT("1 = run the gore test as the VR game even without a headset (desktop-emulated hands)."));

static bool HeadsetPresent()
{
	return CVarGoreTestVR.GetValueOnGameThread() != 0 || (GEngine && GEngine->XRSystem.IsValid() && GEngine->XRSystem->GetHMDDevice() && GEngine->XRSystem->GetHMDDevice()->IsHMDEnabled());
}

UClass* ABBGoreTestGameMode::GetDefaultPawnClassForController_Implementation(AController* InController)
{
	return HeadsetPresent() ? ABBVRPawn::StaticClass() : ABBGoreTestPawn::StaticClass();   // headset = the real VR player
}

ABBGoreTestGameMode::ABBGoreTestGameMode()
{
	DefaultPawnClass = ABBGoreTestPawn::StaticClass();
	PlayerControllerClass = APlayerController::StaticClass();
}

void ABBGoreTestGameMode::StartPlay()
{
	Super::StartPlay();
	ResetDummy();
	ResetBlade();
	if (HeadsetPresent() && Blade.IsValid())
	{
		Blade->SetActorLocationAndRotation(VRBladeLocation, FRotator::ZeroRotator);
		Blade->SetVRMode(true);
		FActorSpawnParameters P;
		P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		GetWorld()->SpawnActor<ABBPlaytestKit>(FVector(110.f, -60.f, 0.f), FRotator::ZeroRotator, P);   // summon-dummy button
	}
}

void ABBGoreTestGameMode::ResetDummy()
{
	UWorld* W = GetWorld();
	if (ABBPuppet* Old = Dummy.Get()) Old->Destroy();
	for (TActorIterator<ABBSeveredLimb> It(W); It; ++It) It->Destroy();
	for (TActorIterator<ABBGoreManager> It(W); It; ++It) It->Destroy(); // blood drops, splats and pools
	FActorSpawnParameters P;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	Dummy = W->SpawnActor<ABBPuppet>(DummyLocation, FRotator::ZeroRotator, P);
	if (ABBPuppet* D = Dummy.Get())
	{
		// Face the camera (the mesh's own forward is found from its skeleton, like the player avatar).
		D->SetActorRotation(FRotator(0.f, 90.f, 0.f));
	}
}

void ABBGoreTestGameMode::ResetBlade()
{
	if (!Blade.IsValid())
	{
		FActorSpawnParameters P;
		P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		Blade = GetWorld()->SpawnActor<ABBGoreTestBlade>(BladeLocation, FRotator::ZeroRotator, P);
	}
	if (Blade.IsValid()) Blade->SetActorLocationAndRotation(BladeLocation, FRotator(0.f, 90.f, 0.f));
}
