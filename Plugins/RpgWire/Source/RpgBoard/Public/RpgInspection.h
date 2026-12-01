#pragma once
#include "CoreMinimal.h"

// Per-seat keys. Neither display names nor explanatory words select a target.
struct FRpgInspectionSubject { FString Selector, Member; };
struct FRpgInspectionEffect
{
    FString Name, Description, Benefit, Reason, Source;
    int32 State = 0, Participation = 0;
};
struct RPGBOARD_API FRpgInspection
{
    FString Action, Target, Description, Refusal;
    bool bAvailable = false;
    TArray<TPair<FString,FString>> Facts;
    TArray<FRpgInspectionEffect> ActorEffects, HeldEffects;
    FString Format(bool bFull) const;
};
