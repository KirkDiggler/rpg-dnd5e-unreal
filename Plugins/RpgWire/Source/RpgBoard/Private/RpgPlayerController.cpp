#include "RpgPlayerController.h"

#include "Camera/CameraActor.h"
#include "Components/InputComponent.h"
#include "InputCoreTypes.h"
#include "RpgBoard.h"
#include "RpgMotion.h"
#include "RpgLook.h"
#include "RpgPlay.h"

void ARpgPlayerController::SetupInputComponent()
{
    Super::SetupInputComponent();
    InputComponent->BindKey(EKeys::LeftMouseButton, IE_Pressed, this, &ARpgPlayerController::OnClick);
    InputComponent->BindKey(EKeys::RightMouseButton, IE_Pressed, this, &ARpgPlayerController::BeginPan);
    InputComponent->BindKey(EKeys::RightMouseButton, IE_Released, this, &ARpgPlayerController::EndPan);
    InputComponent->BindKey(EKeys::MiddleMouseButton, IE_Pressed, this, &ARpgPlayerController::BeginOrbit);
    InputComponent->BindKey(EKeys::MiddleMouseButton, IE_Released, this, &ARpgPlayerController::EndOrbit);
    InputComponent->BindKey(EKeys::F, IE_Pressed, this, &ARpgPlayerController::OnFollow);
    InputComponent->BindAxisKey(EKeys::MouseWheelAxis, this, &ARpgPlayerController::OnWheel);
    InputComponent->BindKey(EKeys::Escape, IE_Pressed, this, &ARpgPlayerController::OnLeave);
}

void ARpgPlayerController::Adopt(ARpgBoard* InBoard, URpgPlay* InPlay)
{
    Board = InBoard;
    Play = InPlay;
    if (ACameraActor* Camera = Board->Camera()) SetViewTarget(Camera);
    bShowMouseCursor = true;
    DefaultMouseCursor = EMouseCursor::Crosshairs;
    FInputModeGameAndUI Mode;
    Mode.SetHideCursorDuringCapture(false);
    SetInputMode(Mode);
}

void ARpgPlayerController::OnClick()
{
    FVector Origin, Direction;
    if (DeprojectMousePositionToWorld(Origin, Direction)) ClickRay(Origin, Direction);
}

void ARpgPlayerController::ClickAtCell(const FIntPoint& Cell)
{
    FVector2D Screen;
    FVector Origin, Direction;
    if (ProjectWorldLocationToScreen(FVector(CentreOf(Cell), 1.0), Screen) &&
        DeprojectScreenPositionToWorld(Screen.X, Screen.Y, Origin, Direction))
    {
        ClickRay(Origin, Direction);
    }
}

void ARpgPlayerController::ClickRay(const FVector& Origin, const FVector& Direction)
{
    if (!IsValid(Board) || !IsValid(Play)) return;
    FString Member;
    FIntPoint Cell;
    if (Board->FigureUnder(Origin, Direction, Member)) Play->ClickFigure(Member);
    else if (Board->FloorUnder(Origin, Direction, Cell)) Play->ClickCell(Cell);
}

void ARpgPlayerController::OnLeave() { if (IsValid(Play)) Play->CancelOrLeave(); }
void ARpgPlayerController::OnFollow() { if (IsValid(Play)) Play->ToggleFollow(); }
void ARpgPlayerController::BeginPan() { bPanHeld = true; if (IsValid(Play)) Play->CancelSelection(); }
void ARpgPlayerController::EndPan() { bPanHeld = false; }
void ARpgPlayerController::BeginOrbit() { bOrbitHeld = true; }
void ARpgPlayerController::EndOrbit() { bOrbitHeld = false; }

void ARpgPlayerController::OnWheel(float Axis)
{
    if (Axis != 0.f && IsValid(Play)) Play->StepLevel(FMath::Sign(Axis));
}

void ARpgPlayerController::RotateInput(float Axis, float DeltaSeconds)
{
    if (Axis != 0.f && IsValid(Play)) Play->Rotate(Axis * RpgLook::kRpgRotateDegPerSecond * DeltaSeconds);
}

void ARpgPlayerController::PlayerTick(float DeltaSeconds)
{
    Super::PlayerTick(DeltaSeconds);
    if (!IsValid(Play) || !PlayerInput) return;
    const auto Axis = [this](const FKey& Positive, const FKey& Negative)
    {
        return float(IsInputKeyDown(Positive)) - float(IsInputKeyDown(Negative));
    };
    RotateInput(Axis(EKeys::E, EKeys::Q), DeltaSeconds);
    float Dx = 0.f, Dy = 0.f;
    GetInputMouseDelta(Dx, Dy);
    if (bOrbitHeld && IsInputKeyDown(EKeys::MiddleMouseButton)) Play->Orbit(Dx * 0.25f, Dy * 0.25f);
    const float PanX = Axis(EKeys::D, EKeys::A) * 900.f * DeltaSeconds;
    const float PanY = Axis(EKeys::W, EKeys::S) * 900.f * DeltaSeconds;
    const bool Drag = bPanHeld && IsInputKeyDown(EKeys::RightMouseButton);
    Play->Pan(PanX - (Drag ? 4.f * Dx : 0.f), PanY - (Drag ? 4.f * Dy : 0.f));
}
