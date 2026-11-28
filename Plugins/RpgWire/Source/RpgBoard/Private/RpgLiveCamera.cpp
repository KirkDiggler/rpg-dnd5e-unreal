#include "RpgBoard.h"

#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "RpgCameraState.h"
#include "RpgPlay.h"

FRpgCameraState& ARpgBoard::CameraState() { return *Rig; }

void ARpgBoard::SetFocus(const FString& Member) { FocusMember = Member; }

void ARpgBoard::SetActing(const FString& Member)
{
    if (ActingMember == Member) return;
    ActingMember = Member;
    bManualLevel = bActingFocus = false;
    if (!bFree && Rig->Level != RpgLook::kRpgDefaultLevel) ChangeCameraLevel(RpgLook::kRpgDefaultLevel);
}

void ARpgBoard::ChangeCameraLevel(int32 Level)
{
    Rig->SetLevel(Level);
    UE_LOG(LogRpgPlay, Display, TEXT("CAM level %c"), TCHAR('A' + Rig->Level));
}

void ARpgBoard::SetCameraLevel(int32 Level)
{
    bManualLevel = true;
    bActingFocus = false;
    ChangeCameraLevel(Level);
}

void ARpgBoard::StepCameraLevel(int32 Direction)
{
    if (!Direction) return;
    bManualLevel = true;
    bActingFocus = false;
    const int32 Previous = Rig->Level;
    Rig->StepLevel(Direction);
    if (Previous != Rig->Level) UE_LOG(LogRpgPlay, Display, TEXT("CAM level %c"), TCHAR('A' + Rig->Level));
}

void ARpgBoard::OrbitCamera(float Yaw, float Pitch) { Rig->Orbit(Yaw, Pitch); }

void ARpgBoard::PanCamera(float Dx, float Dy)
{
    if (!bHasAim || (Dx == 0.f && Dy == 0.f)) return;
    if (!bFree) ToggleCameraFollow();
    const FRotationMatrix Flat(FRotator(0, Rig->Yaw, 0));
    Aim += Flat.GetScaledAxis(EAxis::Y) * Dx + Flat.GetScaledAxis(EAxis::X) * Dy;
    UE_LOG(LogRpgPlay, Display, TEXT("CAM pan"));
}

void ARpgBoard::ToggleCameraFollow()
{
    bFree = !bFree;
    if (!bFree) AimMember.Reset();
    UE_LOG(LogRpgPlay, Display, TEXT("CAM follow %s"), bFree ? TEXT("off") : TEXT("on"));
}

void ARpgBoard::TickCamera(float DeltaSeconds)
{
    if (!ViewCamera) return;
    const AActor* Focus = Figures.FindRef(FocusMember);
    if (!IsValid(Focus) && !(bFree && bHasAim))
    {
        bHasAim = false;
        RefitCamera();
        return;
    }
    const bool bMoving = Rig->IsEasing();
    Rig->Tick(DeltaSeconds);
    if (bMoving && !Rig->IsEasing()) UE_LOG(LogRpgPlay, Display, TEXT("CAM settle %c"), TCHAR('A' + Rig->Level));
    if (!bFree || !bHasAim)
    {
        const AActor* Acting = Figures.FindRef(ActingMember);
        if (!bManualLevel && bHasAim && ActingMember != FocusMember && IsValid(Acting) && !bActingFocus)
        {
            const FVector At(Acting->GetActorLocation().X, Acting->GetActorLocation().Y, Rig->CurrentHeight);
            bActingFocus = Rig->ShouldEaseToActing(Rig->Project(At));
            if (bActingFocus) ChangeCameraLevel(FRpgCameraState::LevelForTurn(true));
        }
        const bool bUseActing = bActingFocus && IsValid(Acting);
        const FString& Member = bUseActing ? ActingMember : FocusMember;
        const FVector Loc = (bUseActing ? Acting : Focus)->GetActorLocation();
        const FVector GroundAim(Loc.X, Loc.Y, 0.0);
        if (AimMember != Member || !bHasAim)
        {
            AimMember = Member;
            AimFrom = Aim;
            AimElapsed = bHasAim ? 0.f : RpgLook::kRpgEaseSeconds;
        }
        AimElapsed = FMath::Min(AimElapsed + DeltaSeconds, RpgLook::kRpgEaseSeconds);
        const float T = AimElapsed / RpgLook::kRpgEaseSeconds;
        Aim = FMath::Lerp(AimFrom, GroundAim, T * T * (3.f - 2.f * T));
        bHasAim = true;
    }
    const FRotator Rotation(Rig->CurrentPitch, Rig->Yaw, 0);
    ViewCamera->SetActorLocationAndRotation(Aim + FVector(0, 0, Rig->CurrentHeight) - Rotation.Vector() * Rig->CurrentDist, Rotation);
    UCameraComponent* Camera = ViewCamera->GetCameraComponent();
    Camera->SetFieldOfView(Rig->CurrentFov);
    Rig->SetView(ViewCamera->GetActorTransform(), Camera->AspectRatio);
}
