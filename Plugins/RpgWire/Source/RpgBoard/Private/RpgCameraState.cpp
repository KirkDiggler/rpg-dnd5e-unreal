#include "RpgCameraState.h"

using namespace RpgLook;

void FRpgCameraState::SetLevel(int32 InLevel)
{
    Level = FMath::Clamp(InLevel, 0, int32(UE_ARRAY_COUNT(kRpgCameraLevels)) - 1);
    FromDist = CurrentDist;
    FromPitch = CurrentPitch;
    FromFov = CurrentFov;
    FromHeight = CurrentHeight;
    TargetPitch = kRpgCameraLevels[Level].PitchDeg;
    Elapsed = 0.f;
}

void FRpgCameraState::StepLevel(int32 Direction)
{
    const int32 Next = FMath::Clamp(Level + FMath::Sign(Direction), 0, int32(UE_ARRAY_COUNT(kRpgCameraLevels)) - 1);
    if (Next != Level) SetLevel(Next);
}

void FRpgCameraState::SetYaw(float Degrees) { Yaw = FRotator::NormalizeAxis(Degrees); }

void FRpgCameraState::Orbit(float YawDelta, float PitchDelta)
{
    SetYaw(Yaw + YawDelta);
    if (PitchDelta != 0.f)
        FromPitch = TargetPitch = CurrentPitch = FMath::Clamp(CurrentPitch + PitchDelta, kRpgTiltMinDeg, kRpgTiltMaxDeg);
}

void FRpgCameraState::Tick(float DeltaSeconds)
{
    if (!IsEasing()) return;
    Elapsed = FMath::Min(Elapsed + DeltaSeconds, kRpgEaseSeconds);
    const float T = Elapsed / kRpgEaseSeconds;
    const float Ease = T * T * (3.f - 2.f * T);
    const auto& To = kRpgCameraLevels[Level];
    CurrentDist = FMath::Lerp(FromDist, float(To.DistCm), Ease);
    CurrentPitch = FMath::Lerp(FromPitch, TargetPitch, Ease);
    CurrentFov = FMath::Lerp(FromFov, To.FovDeg, Ease);
    CurrentHeight = FMath::Lerp(FromHeight, To.HeightCm, Ease);
}

bool FRpgCameraState::ShouldEaseToActing(FVector2D Ndc) const
{
    return FMath::Abs(Ndc.X) > kRpgDeadZone || FMath::Abs(Ndc.Y) > kRpgDeadZone;
}

int32 FRpgCameraState::LevelForTurn(bool bOutside) { return kRpgDefaultLevel + int32(bOutside); }

FVector2D FRpgCameraState::Project(const FVector& World) const
{
    const FVector Local = View.InverseTransformPositionNoScale(World);
    if (Local.X <= 0.0) return FVector2D(2.0, 2.0);
    const double HalfWidth = Local.X * FMath::Tan(FMath::DegreesToRadians(CurrentFov * 0.5));
    return FVector2D(Local.Y / HalfWidth, Local.Z * Aspect / HalfWidth);
}

void FRpgCameraState::SetView(const FTransform& Transform, double AspectRatio)
{
    View = Transform;
    Aspect = AspectRatio;
}
