// RpgShow: private, authored presentation acts read without a world.
//
// The engine says which seated member receives a fade, words, or relocation.
// This model only preserves that order and duration. A board supplies the
// actual relocation when the black screen reaches that act.
#pragma once

#include "CoreMinimal.h"
#include "RpgSession.h"

enum class ERpgShowStep { FadeOut, Words, Relocate, FadeIn };

struct RPGCLIENT_API FRpgShowStep
{
    ERpgShowStep Kind = ERpgShowStep::FadeOut;
    FString Member;
    FString Words;
    TOptional<rpgwire::Relocation> Relocation;
    FString Id;
};

// What a viewport needs for this frame. bWords distinguishes an authored
// empty line from no authored words at all.
struct RPGCLIENT_API FRpgShowFrame
{
    float Fade = 0.f;
    FString Words;
    bool bWords = false;
    bool operator==(const FRpgShowFrame&) const = default;
};

// A local presentation queue. It never blocks record or view reads. Retained
// acts are deliberately not queued: their facts remain available to history,
// but their one-shot presentation is over.
class RPGCLIENT_API FRpgShowPlayback
{
public:
    // Retains exactly the kinds this model can present. False means the act is
    // not a new one-shot cue (including every catch-up act).
    bool Enqueue(const rpgwire::Act& Act);

    // Moves local playback forward. FadeSeconds and WordSeconds are look
    // choices owned by the board. Relocations are delivered exactly once,
    // after every earlier queued cue has completed and TryRelocate accepts
    // the cut. A blocked cut keeps the preceding cover, without replaying
    // the cue or spending that wait on the fade-in. The returned steps are
    // completed timed cues, used by a host to release a covered view.
    TArray<FRpgShowStep> Tick(float DeltaSeconds, float FadeSeconds, float WordSeconds,
        TFunctionRef<bool(const FRpgShowStep&)> TryRelocate);

    bool HasRelocation(const FString& Id, const FString& Member) const;
    const FRpgShowFrame& Frame() const { return CurrentFrame; }
    bool IsIdle() const { return !Current.IsSet() && Pending.IsEmpty(); }
    void Reset();

private:
    void StartNext();
    void RefreshFrame(float FadeSeconds);

    TArray<FRpgShowStep> Pending;
    TOptional<FRpgShowStep> Current;
    float Elapsed = 0.f;
    FRpgShowFrame CurrentFrame;
};
