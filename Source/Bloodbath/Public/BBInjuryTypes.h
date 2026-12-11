#pragma once

#include "CoreMinimal.h"
#include "BBInjuryTypes.generated.h"

/** Damageable regions. Matches the split pieces of the character mesh. */
UENUM(BlueprintType)
enum class EBBBodyPart : uint8
{
	Head,
	Torso,
	UpperArmL,
	ForearmL,
	HandL,
	UpperArmR,
	ForearmR,
	HandR,
	LegL,
	LegR,
	MAX UMETA(Hidden)
};
ENUM_RANGE_BY_COUNT(EBBBodyPart, EBBBodyPart::MAX);

UENUM(BlueprintType)
enum class EBBDamageKind : uint8
{
	Blunt,   // bruises/fractures, little bleeding, never severs
	Sharp,   // cuts, bleeds, can sever limbs
	Pierce,  // stabs/arrows, deep bleeding, rarely severs
	Tear     // grabbed and ripped: pulls a limb off at the joint
};

UENUM(BlueprintType)
enum class EBBPartCondition : uint8
{
	Healthy,
	Injured,   // reduced function
	Crippled,  // barely usable
	Severed    // gone (limbs) / destroyed (head, torso -> death)
};

UENUM(BlueprintType)
enum class EBBVitalState : uint8
{
	Alive,
	Incapacitated, // down, bleeding out, can be treated
	Dead
};

USTRUCT(BlueprintType)
struct FBBPartState
{
	GENERATED_BODY()

	/** 0..100, server-owned. */
	UPROPERTY(BlueprintReadOnly) float Integrity = 100.f;

	/** Blood volume lost per second from this wound (fraction of total blood, 0..1). */
	UPROPERTY(BlueprintReadOnly) float BleedRate = 0.f;

	UPROPERTY(BlueprintReadOnly) EBBPartCondition Condition = EBBPartCondition::Healthy;
};

/** One hit as judged by the server. */
USTRUCT(BlueprintType)
struct FBBHit
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite) EBBBodyPart Part = EBBBodyPart::Torso;
	UPROPERTY(BlueprintReadWrite) EBBDamageKind Kind = EBBDamageKind::Blunt;
	/** Weapon-tip speed at impact in cm/s. Damage scales with this, so slow taps do little. */
	UPROPERTY(BlueprintReadWrite) float ImpactSpeed = 0.f;
	/** Weapon multiplier (e.g. axe 1.4, fist 0.4). */
	UPROPERTY(BlueprintReadWrite) float Severity = 1.f;
	UPROPERTY(BlueprintReadWrite) FVector ImpactPoint = FVector::ZeroVector;
	UPROPERTY(BlueprintReadWrite) FVector ImpactDirection = FVector::ForwardVector;
	UPROPERTY(BlueprintReadWrite) TObjectPtr<AActor> Instigator = nullptr;
	/** Where along the hit part's bone it landed, 0 = its root joint .. 1 = the next joint (-1 = unknown).
	 *  A cut near the far end severs at that joint (an upper-arm hit by the elbow takes the forearm, not the
	 *  whole arm at the shoulder). */
	UPROPERTY(BlueprintReadWrite) float AlongBone = -1.f;
};

namespace BBBody
{
	inline bool IsLeftArm(EBBBodyPart P)  { return P == EBBBodyPart::UpperArmL || P == EBBBodyPart::ForearmL || P == EBBBodyPart::HandL; }
	inline bool IsRightArm(EBBBodyPart P) { return P == EBBBodyPart::UpperArmR || P == EBBBodyPart::ForearmR || P == EBBBodyPart::HandR; }
	inline bool IsLimb(EBBBodyPart P)     { return P != EBBBodyPart::Head && P != EBBBodyPart::Torso; }
	/** The next part down the limb (upper arm -> forearm -> hand), or MAX if none. */
	inline EBBBodyPart ChildPart(EBBBodyPart P)
	{
		switch (P)
		{
		case EBBBodyPart::UpperArmL: return EBBBodyPart::ForearmL;
		case EBBBodyPart::ForearmL: return EBBBodyPart::HandL;
		case EBBBodyPart::UpperArmR: return EBBBodyPart::ForearmR;
		case EBBBodyPart::ForearmR: return EBBBodyPart::HandR;
		default: return EBBBodyPart::MAX;
		}
	}

	/** Parts that go with a severed part (cutting the upper arm takes forearm and hand). */
	BLOODBATH_API void GetDistalParts(EBBBodyPart Part, TArray<EBBBodyPart>& Out);
}
