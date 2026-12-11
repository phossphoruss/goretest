#include "BBGameMode.h"
#include "BBVRPawn.h"
#include "BBArenaGenerator.h"
#include "EngineUtils.h"
#include "BBPlaytest.h"
#include "GameFramework/PlayerController.h"

ABBGameMode::ABBGameMode()
{
	DefaultPawnClass = ABBVRPawn::StaticClass();
	PlayerControllerClass = APlayerController::StaticClass();
}

ABBArenaGenerator* ABBGameMode::FindArena() const
{
	TActorIterator<ABBArenaGenerator> It(GetWorld());
	return It ? *It : nullptr;
}

static void EnsureArenaBuilt(ABBArenaGenerator* Arena, int32 Players)
{
	// Players can log in before actors' BeginPlay (always in PIE): build the arena on demand so the spawn
	// plinths exist. The generator's own BeginPlay then sees it is already built and skips.
	if (Arena && Arena->GetSpawnPoints().Num() == 0)
	{
		Arena->ServerGenerate(Arena->GetSeed() != 0 ? Arena->GetSeed() : FMath::RandRange(1, 1 << 30), Players);
	}
}

void ABBGameMode::StartPlay()
{
	EnsureArenaBuilt(FindArena(), ArenaPlayers);
	Super::StartPlay();
	// Playtest kit (sword + summon-dummy button) beside the first start plinth.
	if (ABBArenaGenerator* Arena = FindArena())
	{
		if (Arena->GetSpawnPoints().Num() > 0)
		{
			const FTransform& Sp = Arena->GetSpawnPoints()[0];
			FActorSpawnParameters P;
			P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			const FVector Loc = Sp.GetLocation() + Sp.GetRotation().GetForwardVector() * 150.f + Sp.GetRotation().GetRightVector() * -60.f;
			GetWorld()->SpawnActor<ABBPlaytestKit>(Loc, FRotator::ZeroRotator, P);
		}
	}
}

void ABBGameMode::RestartPlayer(AController* NewPlayer)
{
	ABBArenaGenerator* Arena = FindArena();
	EnsureArenaBuilt(Arena, ArenaPlayers);
	if (NewPlayer && Arena && Arena->GetSpawnPoints().Num() > 0)
	{
		const TArray<FTransform>& Spawns = Arena->GetSpawnPoints();
		const FTransform Xf = Spawns[NextSpawn++ % Spawns.Num()];
		RestartPlayerAtTransform(NewPlayer, Xf);
		return;
	}
	Super::RestartPlayer(NewPlayer);
}
