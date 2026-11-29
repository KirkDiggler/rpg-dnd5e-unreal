#pragma once
#include "Subsystems/GameInstanceSubsystem.h"
#include "RpgPlay.h"
#include "RpgNextSeat.generated.h"

// One-shot handoff across local map travel. Only connection/seat identity
// survives the old world; never history, discovered cells or stream cursors.
UCLASS()
class URpgNextSeat final : public UGameInstanceSubsystem
{
    GENERATED_BODY()
public:
    TOptional<FRpgTarget> Pending;
};
