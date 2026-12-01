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
    // Lock the complete discrete chord/event surface: held controls must have
    // both edges, and an extra action (e.g. E -> End Turn) cannot hide in it.
    TSet<TPair<FKey, EInputEvent>> Expected;
    for (const FKey& Key : {EKeys::LeftMouseButton, EKeys::F, EKeys::I, EKeys::Escape})
        Expected.Add({Key, IE_Pressed});
    const TMap<FKey, bool ARpgPlayerController::*> Held{
        {EKeys::Q, &ARpgPlayerController::bQHeld}, {EKeys::E, &ARpgPlayerController::bEHeld},
        {EKeys::W, &ARpgPlayerController::bWHeld}, {EKeys::A, &ARpgPlayerController::bAHeld},
        {EKeys::S, &ARpgPlayerController::bSHeld}, {EKeys::D, &ARpgPlayerController::bDHeld},
        {EKeys::RightMouseButton, &ARpgPlayerController::bPanHeld},
        {EKeys::MiddleMouseButton, &ARpgPlayerController::bOrbitHeld},
    };
    for (const auto& Entry : Held)
    {
        Expected.Add({Entry.Key, IE_Pressed});
        Expected.Add({Entry.Key, IE_Released});
    }
    for (const FInputKeyBinding& Binding : PC->InputComponent->KeyBindings)
    {
        const FKey& Key = Binding.Chord.Key;
        TestEqual(FString::Printf(TEXT("one unmodified binding for %s / %d"), *Key.ToString(), int32(Binding.KeyEvent)),
            Expected.Remove({Key, Binding.KeyEvent}), 1);
        TestTrue(TEXT("no chord modifiers"), !Binding.Chord.bShift && !Binding.Chord.bCtrl && !Binding.Chord.bAlt && !Binding.Chord.bCmd);
        if (const auto* Flag = Held.Find(Key))
        {
            const bool bPressed = Binding.KeyEvent == IE_Pressed;
            PC->*(*Flag) = !bPressed;
            Binding.KeyDelegate.Execute(Key);
            TestEqual(Key.ToString() + TEXT(" updates its held flag"), PC->*(*Flag), bPressed);
        }
    }
    TestEqual(TEXT("all held inputs and discrete actions are bound"), Expected.Num(), 0);
    TestTrue(TEXT("the only axis key binding is the wheel"), PC->InputComponent->AxisKeyBindings.Num() == 1 &&
        PC->InputComponent->AxisKeyBindings[0].AxisKey == EKeys::MouseWheelAxis);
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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRpgWheelPanelTest, "RpgClient.RpgBoard.Controls.WheelOverThePanelDoesNotZoom", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRpgWheelPanelTest::RunTest(const FString& Parameters)
{
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
    auto* Board = World->SpawnActor<ARpgBoard>();
    auto* Play = URpgPlay::Create(Board, Board, {}, {}, {});
    const int32 Initial = Board->CameraState().Level;
    Play->WheelStep(1.f, true);
    TestEqual(TEXT("wheel over panel leaves the camera level alone"), Board->CameraState().Level, Initial);
    Play->WheelStep(1.f, false);
    TestEqual(TEXT("wheel away from panel steps the camera"), Board->CameraState().Level, Initial + 1);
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
