#pragma once

#include "RpgLook.h"

class FRpgCameraState
{
public:
    void SetLevel(int32 InLevel);
    void StepLevel(int32 Direction);
    void SetYaw(float Degrees);
    void Orbit(float YawDelta, float PitchDelta);
    void Tick(float DeltaSeconds);
    bool ShouldEaseToActing(FVector2D ActingNdc) const;
    static int32 LevelForTurn(bool bOutside);
    FVector2D Project(const FVector& World) const;
    void SetView(const FTransform& Transform, double AspectRatio);

    int32 Level = RpgLook::kRpgDefaultLevel;
    float Yaw = 90.f;
    float CurrentDist = 3300.f;
    float CurrentPitch = -60.f;
    float CurrentFov = 42.f;
    float CurrentHeight = 96.f;
    bool IsEasing() const { return Elapsed < RpgLook::kRpgEaseSeconds; }

private:
    float Elapsed = RpgLook::kRpgEaseSeconds;
    float FromDist = CurrentDist, FromPitch = CurrentPitch, FromFov = CurrentFov, FromHeight = CurrentHeight;
    float TargetPitch = CurrentPitch;
    FTransform View = FTransform::Identity;
    double Aspect = 16.0 / 9.0;
};
