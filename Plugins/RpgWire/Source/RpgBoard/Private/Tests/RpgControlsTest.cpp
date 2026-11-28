#if WITH_DEV_AUTOMATION_TESTS
#include "Components/InputComponent.h"
#include "Engine/World.h"
#include "InputCoreTypes.h"
#include "Misc/AutomationTest.h"
#include "RpgBoard.h"
#include "RpgCameraState.h"
#include "RpgPlay.h"
#include "RpgPlayerController.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRpgNoEndTurnKeyTest, "RpgClient.RpgBoard.Controls.NoKeyEndsATurn", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRpgNoEndTurnKeyTest::RunTest(const FString& Parameters)
{
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
    auto* PC = World->SpawnActor<ARpgPlayerController>();
    if (!PC->InputComponent) PC->SetupInputComponent();
    for (const FInputKeyBinding& Binding : PC->InputComponent->KeyBindings)
        TestFalse(TEXT("E has no discrete action binding"), Binding.Chord.Key == EKeys::E);
    World->DestroyWorld(false);
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRpgWheelControlTest, "RpgClient.RpgBoard.Controls.WheelStepsTheLevel", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRpgWheelControlTest::RunTest(const FString& Parameters)
{
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
    auto* Board = World->SpawnActor<ARpgBoard>();
    auto* PC = World->SpawnActor<ARpgPlayerController>();
    PC->Play = URpgPlay::Create(Board, Board, {}, {}, {});
    PC->OnWheel(1.f);
    TestEqual(TEXT("up one level"), Board->CameraState().Level, 2);
    PC->OnWheel(1.f);
    PC->OnWheel(1.f);
    TestEqual(TEXT("clamp at D"), Board->CameraState().Level, 3);
    World->DestroyWorld(false);
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRpgRotateControlTest, "RpgClient.RpgBoard.Controls.RotateMovesYawNotPitch", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRpgRotateControlTest::RunTest(const FString& Parameters)
{
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
    auto* Board = World->SpawnActor<ARpgBoard>();
    auto* PC = World->SpawnActor<ARpgPlayerController>();
    PC->Play = URpgPlay::Create(Board, Board, {}, {}, {});
    PC->RotateInput(-1.f, 1.f);
    TestEqual(TEXT("Q for one second rotates -70 degrees"), Board->CameraState().Yaw, 20.f);
    TestEqual(TEXT("rotation leaves tilt alone"), Board->CameraState().CurrentPitch, -60.f);
    World->DestroyWorld(false);
    return !HasAnyErrors();
}
#endif
