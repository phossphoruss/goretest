#include "BBInjuryComponent.h"
#include "Net/UnrealNetwork.h"

void BBBody::GetDistalParts(EBBBodyPart Part, TArray<EBBBodyPart>& Out)
{
	Out.Reset();
	Out.Add(Part);
	switch (Part)
	{
	case EBBBodyPart::UpperArmL: Out.Add(EBBBodyPart::ForearmL); Out.Add(EBBBodyPart::HandL); break;
	case EBBBodyPart::ForearmL:  Out.Add(EBBBodyPart::HandL); break;
	case EBBBodyPart::UpperArmR: Out.Add(EBBBodyPart::ForearmR); Out.Add(EBBBodyPart::HandR); break;
	case EBBBodyPart::ForearmR:  Out.Add(EBBBodyPart::HandR); break;
	default: break;
	}
}

namespace
{
	float KindMultiplier(EBBDamageKind K)
	{
		switch (K)
		{
		case EBBDamageKind::Sharp: return 0.85f;
		case EBBDamageKind::Pierce: return 0.95f;
		case EBBDamageKind::Tear: return 0.9f;
		default: return 1.f;
		}
	}

	float PartMultiplier(EBBBodyPart P)
	{
		switch (P)
		{
		case EBBBodyPart::Head: return 1.6f;
		case EBBBodyPart::Torso: return 0.7f;
		case EBBBodyPart::HandL: case EBBBodyPart::HandR: return 1.3f;
		default: return 1.f;
		}
	}

	/** Fraction of total blood per second, per point of damage. */
	float BleedPerDamage(EBBDamageKind K)
	{
		switch (K)
		{
		case EBBDamageKind::Sharp: return 0.0003f;
		case EBBDamageKind::Pierce: return 0.0004f;
		case EBBDamageKind::Tear: return 0.0003f;
		default: return 0.00003f;
		}
	}

	float ConditionFunction(EBBPartCondition C)
	{
		switch (C)
		{
		case EBBPartCondition::Healthy: return 1.f;
		case EBBPartCondition::Injured: return 0.7f;
		case EBBPartCondition::Crippled: return 0.3f;
		default: return 0.f;
		}
	}

	constexpr float SeverDamageThreshold = 45.f; // one sharp hit this hard takes a limb clean off
	constexpr float StumpBleed = 0.012f; // ~45 s from healthy to downed if untreated
}

UBBInjuryComponent::UBBInjuryComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickInterval = 0.1f; // bleeding doesn't need per-frame precision
	SetIsReplicatedByDefault(true);
	ResetParts();
}

void UBBInjuryComponent::ResetParts()
{
	Parts.Init(FBBPartState(), (int32)EBBBodyPart::MAX);
	LocalConditions.Init(EBBPartCondition::Healthy, (int32)EBBBodyPart::MAX);
	BloodVolume = 1.f;
	VitalState = EBBVitalState::Alive;
}

void UBBInjuryComponent::BeginPlay()
{
	Super::BeginPlay();
	// Only the server simulates bleeding; clients just display replicated state.
	SetComponentTickEnabled(GetOwner() && GetOwner()->HasAuthority());
}

void UBBInjuryComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(UBBInjuryComponent, Parts);
	DOREPLIFETIME(UBBInjuryComponent, BloodVolume);
	DOREPLIFETIME(UBBInjuryComponent, VitalState);
}

float UBBInjuryComponent::ComputeDamage(const FBBHit& Hit, float InDamagePerSpeed, float InMinImpactSpeed)
{
	const float Speed = Hit.ImpactSpeed - InMinImpactSpeed;
	if (Speed <= 0.f) return 0.f;
	return Speed * InDamagePerSpeed * FMath::Max(Hit.Severity, 0.f) * KindMultiplier(Hit.Kind) * PartMultiplier(Hit.Part);
}

namespace
{
	/** The cut comes off at the joint nearest the blade: a hit in the far part of a bone severs at the next joint down. */
	EBBBodyPart SeverPartFor(const FBBHit& Hit)
	{
		const EBBBodyPart Child = BBBody::ChildPart(Hit.Part);
		if (Child != EBBBodyPart::MAX && Hit.AlongBone > 0.6f) return Child;
		return Hit.Part;
	}
}

bool UBBInjuryComponent::ApplyHit(const FBBHit& Hit)
{
	if (!GetOwner() || !GetOwner()->HasAuthority() || VitalState == EBBVitalState::Dead) return false;
	if (Hit.Part >= EBBBodyPart::MAX) return false;

	const int32 Idx = (int32)Hit.Part;
	FBBPartState& S = Parts[Idx];
	if (S.Condition == EBBPartCondition::Severed) return false; // can't hit what isn't there

	const float Damage = ComputeDamage(Hit, DamagePerSpeed, MinImpactSpeed);
	if (Damage <= 0.f) return false;

	S.Integrity = FMath::Max(0.f, S.Integrity - Damage);
	S.BleedRate += Damage * BleedPerDamage(Hit.Kind);
	MulticastHitFX(Hit.Part, Hit.ImpactPoint, Hit.ImpactDirection.GetSafeNormal(), Damage, Hit.Kind);

	if (S.Integrity <= 0.f)
	{
		if (Hit.Part == EBBBodyPart::Head)
		{
			SetCondition(Hit.Part, EBBPartCondition::Crippled);
			SetVital(EBBVitalState::Dead);
		}
		else if (Hit.Part == EBBBodyPart::Torso)
		{
			SetCondition(Hit.Part, EBBPartCondition::Crippled);
			S.BleedRate = FMath::Max(S.BleedRate, 0.008f);
			SetVital(EBBVitalState::Incapacitated);
		}
		else if (Hit.Kind == EBBDamageKind::Blunt)
		{
			SetCondition(Hit.Part, EBBPartCondition::Crippled); // smashed, not cut off
		}
		else
		{
			Sever(SeverPartFor(Hit), Hit.ImpactDirection);
		}
	}
	else if (BBBody::IsLimb(Hit.Part) && (Hit.Kind == EBBDamageKind::Sharp || Hit.Kind == EBBDamageKind::Tear) && Damage >= SeverDamageThreshold)
	{
		Sever(SeverPartFor(Hit), Hit.ImpactDirection);
	}
	else
	{
		SetCondition(Hit.Part, S.Integrity > 70.f ? EBBPartCondition::Healthy
			: S.Integrity > 25.f ? EBBPartCondition::Injured : EBBPartCondition::Crippled);
	}

	// Head trauma short of death knocks the player down.
	if (Hit.Part == EBBBodyPart::Head && VitalState == EBBVitalState::Alive && Damage >= 40.f)
	{
		SetVital(EBBVitalState::Incapacitated);
	}

	OnRep_Parts(); // server raises the same events clients will
	return true;
}

void UBBInjuryComponent::Sever(EBBBodyPart Part, const FVector& Direction)
{
	TArray<EBBBodyPart> Gone;
	BBBody::GetDistalParts(Part, Gone);
	for (EBBBodyPart P : Gone)
	{
		FBBPartState& S = Parts[(int32)P];
		S.Integrity = 0.f;
		S.BleedRate = 0.f;
		S.Condition = EBBPartCondition::Severed;
	}
	Parts[(int32)Part].BleedRate = StumpBleed; // the stump bleeds, not the lost piece
	MulticastSevered(Part, Direction.GetSafeNormal());
}

void UBBInjuryComponent::MulticastHitFX_Implementation(EBBBodyPart Part, FVector_NetQuantize Point, FVector_NetQuantizeNormal Direction, float Damage, EBBDamageKind Kind)
{
	OnHitFX.Broadcast(Part, Point, Direction, Damage, Kind);
}

void UBBInjuryComponent::MulticastSevered_Implementation(EBBBodyPart Part, FVector Direction)
{
	OnPartSevered.Broadcast(Part, Direction);
}

void UBBInjuryComponent::SetCondition(EBBBodyPart Part, EBBPartCondition NewCondition)
{
	Parts[(int32)Part].Condition = NewCondition;
}

void UBBInjuryComponent::TreatPart(EBBBodyPart Part, float Amount)
{
	if (!GetOwner() || !GetOwner()->HasAuthority() || VitalState == EBBVitalState::Dead || Part >= EBBBodyPart::MAX) return;
	FBBPartState& S = Parts[(int32)Part];
	S.BleedRate *= 1.f - FMath::Clamp(Amount, 0.f, 1.f);
	if (S.BleedRate < 0.0005f) S.BleedRate = 0.f;
	if (S.Condition != EBBPartCondition::Severed)
	{
		S.Integrity = FMath::Min(100.f, S.Integrity + 15.f * Amount);
		if (S.Condition == EBBPartCondition::Injured && S.Integrity > 70.f) SetCondition(Part, EBBPartCondition::Healthy);
	}
	OnRep_Parts();
}

bool UBBInjuryComponent::Revive(float RestoreBlood)
{
	if (!GetOwner() || !GetOwner()->HasAuthority() || VitalState != EBBVitalState::Incapacitated) return false;
	for (FBBPartState& S : Parts) S.BleedRate = FMath::Min(S.BleedRate, 0.002f);
	BloodVolume = FMath::Max(BloodVolume, IncapacitateBlood + RestoreBlood);
	if (Parts[(int32)EBBBodyPart::Torso].Integrity <= 0.f) Parts[(int32)EBBBodyPart::Torso].Integrity = 10.f;
	SetVital(EBBVitalState::Alive);
	OnRep_Parts();
	return true;
}

float UBBInjuryComponent::GetTotalBleedRate() const
{
	float Total = 0.f;
	for (const FBBPartState& S : Parts) Total += S.BleedRate;
	return Total;
}

float UBBInjuryComponent::GetArmFunction(bool bLeft) const
{
	const EBBBodyPart Upper = bLeft ? EBBBodyPart::UpperArmL : EBBBodyPart::UpperArmR;
	const EBBBodyPart Fore = bLeft ? EBBBodyPart::ForearmL : EBBBodyPart::ForearmR;
	const EBBBodyPart Hand = bLeft ? EBBBodyPart::HandL : EBBBodyPart::HandR;
	if (IsSevered(Upper)) return 0.f;
	if (IsSevered(Fore)) return 0.35f * ConditionFunction(GetPart(Upper).Condition); // short stump can still shove
	float F = ConditionFunction(GetPart(Upper).Condition) * ConditionFunction(GetPart(Fore).Condition);
	F *= IsSevered(Hand) ? 0.6f : FMath::Lerp(0.5f, 1.f, ConditionFunction(GetPart(Hand).Condition));
	return VitalState == EBBVitalState::Alive ? F : F * 0.25f; // downed players can only crawl
}

bool UBBInjuryComponent::HasHand(bool bLeft) const
{
	return !IsSevered(bLeft ? EBBBodyPart::HandL : EBBBodyPart::HandR);
}

float UBBInjuryComponent::GetLegFunction() const
{
	return 0.5f * (ConditionFunction(GetPart(EBBBodyPart::LegL).Condition) + ConditionFunction(GetPart(EBBBodyPart::LegR).Condition));
}

void UBBInjuryComponent::SetVital(EBBVitalState NewState)
{
	if (VitalState == NewState || VitalState == EBBVitalState::Dead) return;
	VitalState = NewState;
	OnRep_VitalState();
}

void UBBInjuryComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	if (!GetOwner()->HasAuthority() || VitalState == EBBVitalState::Dead) return;

	float Loss = GetTotalBleedRate();
	if (VitalState == EBBVitalState::Incapacitated) Loss += BleedOutRate;
	if (Loss <= 0.f) return;

	BloodVolume = FMath::Max(0.f, BloodVolume - Loss * DeltaTime);
	const float Clot = FMath::Clamp(1.f - ClotRate * DeltaTime, 0.f, 1.f);
	for (FBBPartState& S : Parts)
	{
		S.BleedRate *= Clot;
		if (S.BleedRate < 0.0002f) S.BleedRate = 0.f;
	}

	if (BloodVolume <= 0.f) SetVital(EBBVitalState::Dead);
	else if (BloodVolume <= IncapacitateBlood && VitalState == EBBVitalState::Alive) SetVital(EBBVitalState::Incapacitated);
}

void UBBInjuryComponent::OnRep_Parts()
{
	if (LocalConditions.Num() != Parts.Num()) LocalConditions.Init(EBBPartCondition::Healthy, Parts.Num());
	for (int32 i = 0; i < Parts.Num(); ++i)
	{
		if (Parts[i].Condition != LocalConditions[i])
		{
			LocalConditions[i] = Parts[i].Condition;
			OnPartChanged.Broadcast((EBBBodyPart)i, Parts[i].Condition);
		}
	}
}

void UBBInjuryComponent::OnRep_VitalState()
{
	OnVitalStateChanged.Broadcast(VitalState);
}
