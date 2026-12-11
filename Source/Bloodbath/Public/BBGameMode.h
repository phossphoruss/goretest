#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "BBGameMode.generated.h"

class ABBArenaGenerator;

/**
 * BLOODBATH game mode: every player is an ABBVRPawn (arm locomotion, body, hitboxes), spawned on a start plinth
 * in the Dead Middle of the procedural arena. If the level's arena has no seed yet, the server picks one.
 */
UCLASS()
class BLOODBATH_API ABBGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	ABBGameMode();

	virtual void StartPlay() override;
	virtual void RestartPlayer(AController* NewPlayer) override;

	/** Players the arena is built for when this mode picks the seed. */
	UPROPERTY(EditAnywhere, Category = "Bloodbath") int32 ArenaPlayers = 15;

private:
	ABBArenaGenerator* FindArena() const;
	int32 NextSpawn = 0;
};
