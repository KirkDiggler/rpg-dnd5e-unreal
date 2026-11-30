#pragma once
#include "RpgPlay.h"

// One local attack presentation. Receipt can enable animation, but only the
// die's completion releases a result. Neither board nor history owns a clock.
struct FRpgRollReveal
{
    FRpgRollCard Card;
    FString Target;
    uint64 Serial = 0;
    TOptional<FRpgRollResult> Result;
    bool Held() const { return Card.Phase == ERpgRollPhase::Waiting || Card.Phase == ERpgRollPhase::Rolling; }
    uint64 Begin(const FString& Id)
    {
        Target = Id; Result.Reset(); Card = {++Serial, ERpgRollPhase::Waiting, {}}; return Serial;
    }
    void Ready(uint64 Ticket, FRpgRollResult Value)
    {
        if (Ticket == Card.Ticket && Card.Phase == ERpgRollPhase::Waiting)
        { Result = MoveTemp(Value); Card.Phase = ERpgRollPhase::Rolling; }
    }
    bool End(uint64 Ticket)
    {
        if (!Held() || Ticket != Card.Ticket) return false;
        Card.Phase = Result ? ERpgRollPhase::Settled : ERpgRollPhase::Hidden;
        Card.Result = MoveTemp(Result); return true;
    }
};
