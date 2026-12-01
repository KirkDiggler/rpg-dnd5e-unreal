#include "RpgPlayerController.h"

#include "Camera/CameraActor.h"
#include "Components/InputComponent.h"
#include "Framework/Application/SlateApplication.h"
#include "InputCoreTypes.h"
#include "RpgBoard.h"
#include "RpgHud.h"
#include "RpgMotion.h"
#include "RpgLook.h"
#include "RpgPlay.h"

template<bool ARpgPlayerController::*Held>
void ARpgPlayerController::BindHeldKey(const FKey& Key)
{
    InputComponent->BindKey(Key, IE_Pressed, this, &ARpgPlayerController::SetHeld<Held, true>);
    InputComponent->BindKey(Key, IE_Released, this, &ARpgPlayerController::SetHeld<Held, false>);
}

void ARpgPlayerController::SetupInputComponent()
{
    Super::SetupInputComponent();
    InputComponent->BindKey(EKeys::LeftMouseButton, IE_Pressed, this, &ARpgPlayerController::OnClick);
    InputComponent->BindKey(EKeys::RightMouseButton, IE_Pressed, this, &ARpgPlayerController::BeginPan);
    InputComponent->BindKey(EKeys::RightMouseButton, IE_Released, this, &ARpgPlayerController::EndPan);
    InputComponent->BindKey(EKeys::MiddleMouseButton, IE_Pressed, this, &ARpgPlayerController::BeginOrbit);
    InputComponent->BindKey(EKeys::MiddleMouseButton, IE_Released, this, &ARpgPlayerController::EndOrbit);
    InputComponent->BindKey(EKeys::I, IE_Pressed, this, &ARpgPlayerController::OnInspect);
    InputComponent->BindKey(EKeys::F, IE_Pressed, this, &ARpgPlayerController::OnFollow);
    InputComponent->BindAxisKey(EKeys::MouseWheelAxis, this, &ARpgPlayerController::OnWheel);
    InputComponent->BindKey(EKeys::Escape, IE_Pressed, this, &ARpgPlayerController::OnLeave);
    BindHeldKey<&ARpgPlayerController::bQHeld>(EKeys::Q);
    BindHeldKey<&ARpgPlayerController::bEHeld>(EKeys::E);
    BindHeldKey<&ARpgPlayerController::bWHeld>(EKeys::W);
    BindHeldKey<&ARpgPlayerController::bAHeld>(EKeys::A);
    BindHeldKey<&ARpgPlayerController::bSHeld>(EKeys::S);
    BindHeldKey<&ARpgPlayerController::bDHeld>(EKeys::D);
}

void ARpgPlayerController::FlushPressedKeys()
{
    Super::FlushPressedKeys();
    bQHeld = bEHeld = bWHeld = bAHeld = bSHeld = bDHeld = bPanHeld = bOrbitHeld = false;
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

void ARpgPlayerController::OnInspect() { if (IsValid(Play)) Play->PinInspection(); }

void ARpgPlayerController::OnClick()
{
    if (const auto* Hud = Cast<ARpgHud>(GetHUD()); Hud && FSlateApplication::IsInitialized() &&
        Hud->PointerIsOverPanel(FSlateApplication::Get().GetCursorPos())) return;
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

void ARpgPlayerController::OnLeave()
{
    if (auto* Hud = Cast<ARpgHud>(GetHUD()); Hud && Hud->CloseHistory()) return;
    if (IsValid(Play)) Play->CancelOrLeave();
}
void ARpgPlayerController::OnFollow() { if (IsValid(Play)) Play->ToggleFollow(); }
void ARpgPlayerController::BeginPan() { bPanHeld = true; if (IsValid(Play)) Play->CancelSelection(); }
void ARpgPlayerController::EndPan() { bPanHeld = false; }
void ARpgPlayerController::BeginOrbit() { bOrbitHeld = true; }
void ARpgPlayerController::EndOrbit() { bOrbitHeld = false; }

void ARpgPlayerController::OnWheel(float Axis)
{
    if (Axis == 0.f || !IsValid(Play)) return;
    const auto* Hud = Cast<ARpgHud>(GetHUD());
    const bool bOverPanel = IsValid(Hud) && FSlateApplication::IsInitialized() &&
        Hud->PointerIsOverPanel(FSlateApplication::Get().GetCursorPos());
    Play->WheelStep(Axis, bOverPanel);
}

void ARpgPlayerController::RotateInput(float Axis, float DeltaSeconds)
{
    if (Axis != 0.f && IsValid(Play)) Play->Rotate(Axis * RpgLook::kRpgRotateDegPerSecond * DeltaSeconds);
}

void ARpgPlayerController::PlayerTick(float DeltaSeconds)
{
    Super::PlayerTick(DeltaSeconds);
    if (!IsValid(Play) || !PlayerInput) return;
    const auto* Hud = Cast<ARpgHud>(GetHUD());
    if (Play->BrowsingTargets() && IsValid(Board) && FSlateApplication::IsInitialized() &&
        !(Hud && Hud->PointerIsOverPanel(FSlateApplication::Get().GetCursorPos())))
    {
        FVector Origin, Direction; FString Member;
        if (DeprojectMousePositionToWorld(Origin, Direction)) Board->FigureUnder(Origin, Direction, Member);
        if (!LastBoardHover || LastBoardHover.GetValue() != Member) Play->FocusTarget(Member);
        LastBoardHover = Member;
    }
    else LastBoardHover.Reset();
    RotateInput(float(bEHeld) - float(bQHeld), DeltaSeconds);
    float Dx = 0.f, Dy = 0.f;
    GetInputMouseDelta(Dx, Dy);
    if (bOrbitHeld) Play->Orbit(Dx * 0.25f, Dy * 0.25f);
    const float PanX = (float(bDHeld) - float(bAHeld)) * 900.f * DeltaSeconds;
    const float PanY = (float(bWHeld) - float(bSHeld)) * 900.f * DeltaSeconds;
    Play->Pan(PanX - (bPanHeld ? 4.f * Dx : 0.f), PanY - (bPanHeld ? 4.f * Dy : 0.f));
}
