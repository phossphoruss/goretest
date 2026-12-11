#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "BBArenaGenerator.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
#include "GameFramework/WorldSettings.h"

namespace
{
	struct FArenaWorld
	{
		UWorld* World;
		FArenaWorld()
		{
			World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("BBArenaTestWorld"));
			GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
			World->InitializeActorsForPlay(FURL());
			World->BeginPlay();
			World->GetWorldSettings()->NotifyBeginPlay();
		}
		~FArenaWorld()
		{
			GEngine->DestroyWorldContext(World);
			World->DestroyWorld(false);
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBBArenaSeedsTest, "Bloodbath.Arena.SeedsAndDeadMiddle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FBBArenaSeedsTest::RunTest(const FString&)
{
	TSet<int64> Hashes;
	const int32 Seeds[] = { 1, 2, 3, 4, 5, 77, 1234 };
	for (int32 i = 0; i < UE_ARRAY_COUNT(Seeds); ++i)
	{
		FArenaWorld W;
		ABBArenaGenerator* Gen = W.World->SpawnActor<ABBArenaGenerator>();
		const int32 Players = (i % 2) ? 15 : 30; // quick and standard matches
		Gen->ServerGenerate(Seeds[i], Players);
		const FBBArenaReport Rep = Gen->Validate();
		AddInfo(Rep.ToString());

		TestTrue(FString::Printf(TEXT("seed %d has the Dead Middle"), Seeds[i]), Rep.bHasDeadMiddle);
		TestEqual(FString::Printf(TEXT("seed %d spawn count"), Seeds[i]), Rep.SpawnPoints, Players);
		TestEqual(FString::Printf(TEXT("seed %d spawns clear"), Seeds[i]), Rep.BlockedSpawns, 0);
		TestEqual(FString::Printf(TEXT("seed %d routes walkable"), Seeds[i]), Rep.BlockedPathSamples, 0);
		TestTrue(FString::Printf(TEXT("seed %d has routes"), Seeds[i]), Rep.Paths >= 4);
		TestTrue(FString::Printf(TEXT("seed %d has ruins"), Seeds[i]), Rep.RuinSites >= 1);
		TestEqual(FString::Printf(TEXT("seed %d one village per district"), Seeds[i]), Rep.Villages, Gen->GetDistricts().Num());
		TestTrue(FString::Printf(TEXT("seed %d villages have houses"), Seeds[i]), Rep.Houses >= Rep.Villages * 4);
		TestTrue(FString::Printf(TEXT("seed %d loot not all in middle"), Seeds[i]), Rep.LootInDeadMiddle * 2 < Rep.LootSpots);
		TestTrue(FString::Printf(TEXT("seed %d sensible object count"), Seeds[i]), Rep.Instances > 5000 && Rep.Instances < 90000);
		Hashes.Add(Rep.LayoutHash);

		// Spawns are inside the Dead Middle.
		for (const FTransform& T : Gen->GetSpawnPoints())
			TestTrue(TEXT("spawn inside Dead Middle"), FVector2D(T.GetLocation()).Size() < Gen->GetDeadMiddleRadius());
	}
	TestEqual(TEXT("every seed gives a different arena"), Hashes.Num(), int32(UE_ARRAY_COUNT(Seeds)));

	// Same seed twice -> identical arena (what clients rely on).
	FArenaWorld W1, W2;
	ABBArenaGenerator* A = W1.World->SpawnActor<ABBArenaGenerator>();
	ABBArenaGenerator* B = W2.World->SpawnActor<ABBArenaGenerator>();
	A->ServerGenerate(42, 30);
	B->ServerGenerate(42, 30);
	TestEqual(TEXT("same seed reproduces the same arena"), A->Validate().LayoutHash, B->Validate().LayoutHash);
	TestEqual(TEXT("same terrain height"), A->GetHeightAt(5000.f, -7000.f), B->GetHeightAt(5000.f, -7000.f));
	return true;
}

#endif
