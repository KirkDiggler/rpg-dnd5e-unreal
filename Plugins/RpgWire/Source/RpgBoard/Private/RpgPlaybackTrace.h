#pragma once
#include "CoreMinimal.h"

// Game-thread testimony, not a scheduler: nothing in playback reads this buffer.
// Game state owns this instance, so changing seats starts a fresh trace.
struct FRpgPlaybackTrace
{
    struct FEntry { FString Cue, Fact, Marker, Effect; };
    void Add(FEntry Row)
    {
#if !UE_BUILD_SHIPPING
        if (Entries.Num() == Capacity) Entries.RemoveAt(0, 1, EAllowShrinking::No);
        Entries.Add(MoveTemp(Row));
#endif
    }
    TArray<FString> Describe() const
    {
        TArray<FString> Rows;
        for (const auto& E : Entries)
        {
            TArray<FString> Parts{E.Cue, E.Fact, E.Marker, E.Effect};
            Parts.RemoveAll([](const FString& Part){ return Part.IsEmpty(); });
            Rows.Add(FString::Join(Parts,TEXT("  ·  ")));
        }
        return Rows;
    }
private:
    static constexpr int32 Capacity = 32;
    TArray<FEntry> Entries;
};
