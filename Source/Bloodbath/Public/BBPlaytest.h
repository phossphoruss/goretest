#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "BBPlaytest.generated.h"

class ABBGoreTestBlade;
class ABBPuppet;
class UStaticMeshComponent;

/**
 * Playtest kit: a sword on a stand you can grab (grip, near the handle; let go to drop it) and a red button on a
 * pedestal that summons a dummy to cut up. Spawned next to the player's start by ABBGameMode.
 */
UCLASS()
class BLOODBATH_API ABBPlaytestKit : public AActor
{
	GENERATED_BODY()

public:
	ABBPlaytestKit();
	virtual void Tick(float DeltaSeconds) override;

	UPROPERTY(EditAnywhere, Category = "Playtest") float GrabRadius = 40.f;
	UPROPERTY(EditAnywhere, Category = "Playtest") float ButtonRadius = 10.f;
	UPROPERTY(EditAnywhere, Category = "Playtest") int32 MaxDummies = 3;

protected:
	virtual void BeginPlay() override;

private:
	UPROPERTY() TObjectPtr<UStaticMeshComponent> Pedestal;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> Button;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> Stand;
	TWeakObjectPtr<ABBGoreTestBlade> Sword;
	TArray<TWeakObjectPtr<ABBPuppet>> Dummies;
	enum class EHolder : uint8 { None, Left, Right };
	EHolder Holder = EHolder::None;
	float ButtonCooldown = 0.f;
	FVector SwordHome;
	void Summon(const FVector& Near, const FVector& Toward);
};
