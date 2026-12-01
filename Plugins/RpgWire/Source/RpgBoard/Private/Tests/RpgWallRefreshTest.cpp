#include "RpgBoard.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWallRefreshPhaseTest, "RpgBoard.Layout.AtlasWallsApplyOnBoardTick", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWallRefreshPhaseTest::RunTest(const FString&)
{
    auto* World = UWorld::CreateWorld(EWorldType::Game,false);
    auto* Board = World->SpawnActor<ARpgBoard>();
    const FRpgWall Wall{TEXT("wall"), FVector::ZeroVector, FVector(100)};
    Board->QueueWalls({Wall});
    TestTrue(TEXT("atlas receipt cannot spawn actors inside a nested game-thread task"),Board->Walls.IsEmpty());
    Board->Tick(0.f);
    TestEqual(TEXT("board presents the opening wall"),Board->Walls.Num(),1);
    const TWeakObjectPtr<AActor> Original = Board->Walls.IsEmpty() ? nullptr : Board->Walls[0].Get();
    Board->QueueWalls({Wall,Wall}); Board->QueueWalls({});
    TestTrue(TEXT("refresh receipt cannot destroy the displayed wall"),Original.IsValid());
    Board->Tick(0.f);
    TestTrue(TEXT("latest empty atlas removes wall on tick"),Board->Walls.IsEmpty() && !Original.IsValid());
    Board->QueueWalls({Wall}); Board->Clear(); Board->Tick(0.f);
    TestTrue(TEXT("old seat cannot publish pending walls after clear"),Board->Walls.IsEmpty());
    World->DestroyWorld(false); return !HasAnyErrors();
}
#endif
