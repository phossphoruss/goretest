#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "BBInjuryTypes.h"
#include "BBInjuryComponent.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FBBPartChanged, EBBBodyPart, Part, EBBPartCondition, NewCondition);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FBBVitalChanged, EBBVitalState, NewState);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FBBPartSevered, EBBBodyPart, Part, FVector, Direction);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_FiveParams(FBBHitFX, EBBBodyPart, Part, FVector, Point, FVector, Direction, float, Damage, EBBDamageKind, Kind);

/**
 * Server-authoritative per-body-part damage, bleeding, incapacitation and bleed-out.
 * No health bar: other systems read the part states (locomotion, grip, visuals, audio).
 * Clients only receive replicated state; every mutating call is ignored unless on the server.
 */
UCLASS(ClassGroup = (Bloodbath), meta = (BlueprintSpawnableComponent))
class BLOODBATH_API UBBInjuryComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UBBInjuryComponent();

	// ---- Server API ----
	/** Applies a hit. Returns true if it changed anything. Server only. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Bloodbath|Injury")
	bool ApplyHit(const FBBHit& Hit);

	/** Bandage/medkit on a part. Reduces bleeding by Amount (0..1 of the wound), heals a little. Server only. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Bloodbath|Injury")
	void TreatPart(EBBBodyPart Part, float Amount);

	/** Another player stabilises an incapacitated player: stops bleed-out and gets them up. Server only. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Bloodbath|Injury")
	bool Revive(float RestoreBlood = 0.15f);

	// ---- Queries (any machine) ----
	UFUNCTION(BlueprintPure, Category = "Bloodbath|Injury")
	const FBBPartState& GetPart(EBBBodyPart Part) const { return Parts[(int32)Part]; }

	UFUNCTION(BlueprintPure, Category = "Bloodbath|Injury")
	bool IsSevered(EBBBodyPart Part) const { return GetPart(Part).Condition == EBBPartCondition::Severed; }

	/** 0 = arm unusable, 1 = fully working. Drives locomotion push strength and grip. */
	UFUNCTION(BlueprintPure, Category = "Bloodbath|Injury")
	float GetArmFunction(bool bLeft) const;

	/** True if the hand on that side still exists (can touch/grab). */
	UFUNCTION(BlueprintPure, Category = "Bloodbath|Injury")
	bool HasHand(bool bLeft) const;

	/** 0..1, legs' contribution to standing / jump boost. */
	UFUNCTION(BlueprintPure, Category = "Bloodbath|Injury")
	float GetLegFunction() const;

	UFUNCTION(BlueprintPure, Category = "Bloodbath|Injury")
	float GetBloodVolume() const { return BloodVolume; }

	UFUNCTION(BlueprintPure, Category = "Bloodbath|Injury")
	float GetTotalBleedRate() const;

	UFUNCTION(BlueprintPure, Category = "Bloodbath|Injury")
	EBBVitalState GetVitalState() const { return VitalState; }

	UPROPERTY(BlueprintAssignable) FBBPartChanged OnPartChanged;
	UPROPERTY(BlueprintAssignable) FBBVitalChanged OnVitalStateChanged;
	/** Fires on every machine when a part comes off (server spawns the physics piece). */
	UPROPERTY(BlueprintAssignable) FBBPartSevered OnPartSevered;
	/** Fires on every machine for each landed hit (blood, sound). Cosmetic, unreliable. */
	UPROPERTY(BlueprintAssignable) FBBHitFX OnHitFX;

	// ---- Tuning ----
	/** Damage per (cm/s of impact speed) before severity/kind multipliers. 600 cm/s swing ~= 30 damage. */
	UPROPERTY(EditAnywhere, Category = "Tuning") float DamagePerSpeed = 0.05f;
	/** Ignore impacts slower than this (cm/s). */
	UPROPERTY(EditAnywhere, Category = "Tuning") float MinImpactSpeed = 150.f;
	/** Blood fraction at or below which the player is incapacitated. */
	UPROPERTY(EditAnywhere, Category = "Tuning") float IncapacitateBlood = 0.45f;
	/** Extra bleed (fraction/s) while incapacitated, so downed players bleed out unless treated. */
	UPROPERTY(EditAnywhere, Category = "Tuning") float BleedOutRate = 0.006f;
	/** Natural clotting: each wound's bleed rate shrinks by this fraction per second. */
	UPROPERTY(EditAnywhere, Category = "Tuning") float ClotRate = 0.01f;

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	/** Pure damage maths, exposed for automated tests. */
	static float ComputeDamage(const FBBHit& Hit, float DamagePerSpeed, float MinImpactSpeed);

protected:
	virtual void BeginPlay() override;

	UPROPERTY(ReplicatedUsing = OnRep_Parts) TArray<FBBPartState> Parts;
	UPROPERTY(Replicated) float BloodVolume = 1.f;
	UPROPERTY(ReplicatedUsing = OnRep_VitalState) EBBVitalState VitalState = EBBVitalState::Alive;

	UFUNCTION() void OnRep_Parts();
	UFUNCTION() void OnRep_VitalState();

	UFUNCTION(NetMulticast, Reliable) void MulticastSevered(EBBBodyPart Part, FVector Direction);
	UFUNCTION(NetMulticast, Unreliable) void MulticastHitFX(EBBBodyPart Part, FVector_NetQuantize Point, FVector_NetQuantizeNormal Direction, float Damage, EBBDamageKind Kind);

private:
	void SetCondition(EBBBodyPart Part, EBBPartCondition NewCondition);
	void Sever(EBBBodyPart Part, const FVector& Direction);
	void SetVital(EBBVitalState NewState);
	void ResetParts();

	/** Last conditions seen on this machine, to raise OnPartChanged from OnRep. */
	TArray<EBBPartCondition> LocalConditions;
};
