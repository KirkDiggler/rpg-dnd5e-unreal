#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "RpgCameraState.h"

#define RPG_CAMERA_TEST(Class, Name) \
    IMPLEMENT_SIMPLE_AUTOMATION_TEST(Class, "RpgClient.RpgBoard.Camera." Name, \
        EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

RPG_CAMERA_TEST(FRpgCameraLevelsTest, "LevelsMatchTheRuling")
bool FRpgCameraLevelsTest::RunTest(const FString& Parameters)
{
    const RpgLook::FRpgCameraLevel Expected[] = {{760,-35,50,125}, {3300,-60,42,96}, {4500,-65,42,96}, {7500,-72,42,96}};
    FRpgCameraState Camera;
    for (int32 I = 0; I < UE_ARRAY_COUNT(Expected); ++I)
    {
        Camera.SetLevel(I);
        Camera.Tick(0.5f);
        TestEqual(TEXT("level distance"), Camera.CurrentDist, float(Expected[I].DistCm));
        TestEqual(TEXT("level pitch"), Camera.CurrentPitch, Expected[I].PitchDeg);
        TestEqual(TEXT("level FOV"), Camera.CurrentFov, Expected[I].FovDeg);
        TestEqual(TEXT("level height"), Camera.CurrentHeight, Expected[I].HeightCm);
    }
    return !HasAnyErrors();
}

RPG_CAMERA_TEST(FRpgCameraWheelTest, "WheelStepsClampAtEnds")
bool FRpgCameraWheelTest::RunTest(const FString& Parameters)
{
    FRpgCameraState Camera;
    Camera.SetLevel(0);
    Camera.StepLevel(-1);
    TestEqual(TEXT("A is the minimum"), Camera.Level, 0);
    Camera.SetLevel(3);
    Camera.StepLevel(1);
    return TestEqual(TEXT("D is the maximum"), Camera.Level, 3);
}

RPG_CAMERA_TEST(FRpgCameraEaseTest, "EaseReachesTargetInHalfSecond")
bool FRpgCameraEaseTest::RunTest(const FString& Parameters)
{
    FRpgCameraState Camera;
    Camera.SetLevel(3);
    Camera.Tick(0.25f);
    TestTrue(TEXT("distance between B and D"), Camera.CurrentDist > 3300.f && Camera.CurrentDist < 7500.f);
    TestTrue(TEXT("pitch between B and D"), Camera.CurrentPitch < -60.f && Camera.CurrentPitch > -72.f);
    Camera.Tick(0.25f);
    TestEqual(TEXT("distance reached D"), Camera.CurrentDist, 7500.f);
    TestEqual(TEXT("pitch reached D"), Camera.CurrentPitch, -72.f);
    return !HasAnyErrors();
}

RPG_CAMERA_TEST(FRpgCameraYawTest, "YawIsNeverChangedByALevel")
bool FRpgCameraYawTest::RunTest(const FString& Parameters)
{
    FRpgCameraState Camera;
    Camera.SetLevel(0);
    Camera.SetYaw(37.f);
    Camera.SetLevel(3);
    Camera.Tick(0.5f);
    return TestEqual(TEXT("still the player's yaw"), Camera.Yaw, 37.f);
}

RPG_CAMERA_TEST(FRpgCameraZoneTest, "DeadZoneEasesOnlyOutsideCentre")
bool FRpgCameraZoneTest::RunTest(const FString& Parameters)
{
    FRpgCameraState Camera;
    TestFalse(TEXT("inside centre"), Camera.ShouldEaseToActing({0.3, 0}));
    TestTrue(TEXT("outside centre"), Camera.ShouldEaseToActing({0.6, 0}));
    return !HasAnyErrors();
}

RPG_CAMERA_TEST(FRpgCameraTiltTest, "TiltClampsToBand")
bool FRpgCameraTiltTest::RunTest(const FString& Parameters)
{
    FRpgCameraState Camera;
    Camera.Orbit(0.f, -35.f);
    TestEqual(TEXT("minimum tilt"), Camera.CurrentPitch, -80.f);
    Camera.Orbit(0.f, 90.f);
    return TestEqual(TEXT("maximum tilt"), Camera.CurrentPitch, -20.f);
}
#undef RPG_CAMERA_TEST
#endif
