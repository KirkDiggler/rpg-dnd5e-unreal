#pragma once

#include "GameFramework/PlayerController.h"
#include "RpgPlayerController.generated.h"

class ARpgBoard;
class URpgPlay;

UCLASS()
class RPGBOARD_API ARpgPlayerController final : public APlayerController
{
    GENERATED_BODY()

public:
    void SetupInputComponent() override;
    void FlushPressedKeys() override;
    void Adopt(ARpgBoard* InBoard, URpgPlay* InPlay);
    void ClickAtCell(const FIntPoint& Cell);
    void PlayerTick(float DeltaSeconds) override;
    void RotateInput(float Axis, float DeltaSeconds);
    void OnLeave();

private:
    friend class FRpgWheelControlTest;
    friend class FRpgRotateControlTest;
    friend class FRpgNoEndTurnKeyTest;
    void OnClick();
    void OnInspect();
    void OnWheel(float Axis);
    void BeginPan();
    void EndPan();
    void BeginOrbit();
    void EndOrbit();
    void OnFollow();
    template<bool ARpgPlayerController::*Held, bool Down>
    void SetHeld() { this->*Held = Down; }

    template<bool ARpgPlayerController::*Held>
    void BindHeldKey(const FKey& Key);

    TOptional<FString> LastBoardHover;
    bool bQHeld = false, bEHeld = false;
    bool bWHeld = false, bAHeld = false, bSHeld = false, bDHeld = false;
    bool bPanHeld = false, bOrbitHeld = false;
    void ClickRay(const FVector& Origin, const FVector& Direction);
    UPROPERTY() TObjectPtr<ARpgBoard> Board;
    UPROPERTY() TObjectPtr<URpgPlay> Play;
};
