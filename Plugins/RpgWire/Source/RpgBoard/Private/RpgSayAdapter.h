#pragma once

#include "RpgPlay.h" // panel contracts, not a play session
#include "RpgSession.h" // seat offer and speech intent values

// Say policy only. Drawn maps stable member IDs to their displayed labels; the
// caller owns scene visibility, selection, session readiness and dispatch.
struct FRpgSayProjection
{
    TOptional<FRpgVerbButton> Button;
    TArray<FRpgTargetRow> TargetRows;
    TArray<FRpgLineChoice> Choices;
    FString SelectedSpeaker;
    TSet<FString> ReplyMembers;
};

struct FRpgSayAdapter
{
    static FRpgSayProjection Project(const rpgwire::Afforded& Offer, const TMap<FString, FString>& Drawn, const FString& Selected);
    static TOptional<rpgwire::SpeechLine> Choose(const rpgwire::Afforded& Offer, const TMap<FString, FString>& Drawn,
        const FString& Selected, const FRpgLineChoice& Choice);
};
