#include "RpgShow.h"

namespace
{
    TOptional<FRpgShowStep> ReadStep(const rpgwire::Act& Act)
    {
        if (Act.catch_up) return {};
        FRpgShowStep Step;
        Step.Member = FString(UTF8_TO_TCHAR(Act.subject.c_str()));
        switch (Act.display)
        {
        case rpgwire::Act::Kind::FadeOut:
            Step.Kind = ERpgShowStep::FadeOut;
            break;
        case rpgwire::Act::Kind::ScreenWords:
            Step.Kind = ERpgShowStep::Words;
            Step.Words = FString(UTF8_TO_TCHAR(Act.words.c_str()));
            break;
        case rpgwire::Act::Kind::Relocate:
            if (!Act.relocation) return {};
            Step.Kind = ERpgShowStep::Relocate;
            Step.Relocation = *Act.relocation;
            Step.Id = FString(UTF8_TO_TCHAR(Act.id.c_str()));
            break;
        case rpgwire::Act::Kind::FadeIn:
            Step.Kind = ERpgShowStep::FadeIn;
            break;
        default:
            return {};
        }
        return Step;
    }
}

bool FRpgShowPlayback::Enqueue(const rpgwire::Act& Act)
{
    const TOptional<FRpgShowStep> Step = ReadStep(Act);
    if (!Step) return false;
    Pending.Add(*Step);
    return true;
}

void FRpgShowPlayback::StartNext()
{
    if (Current || Pending.IsEmpty()) return;
    Current = Pending[0];
    Pending.RemoveAt(0);
    Elapsed = 0.f;
}

void FRpgShowPlayback::RefreshFrame(float FadeSeconds)
{
    // While waiting for a cut, keep the last cover but retire the timed words.
    if (Current && Current->Kind == ERpgShowStep::Relocate)
    {
        CurrentFrame.bWords = false;
        CurrentFrame.Words.Reset();
        return;
    }
    CurrentFrame = {};
    if (!Current) return;
    const float Progress = FadeSeconds > 0.f ? FMath::Clamp(Elapsed / FadeSeconds, 0.f, 1.f) : 1.f;
    switch (Current->Kind)
    {
    case ERpgShowStep::FadeOut:
        CurrentFrame.Fade = Progress;
        break;
    case ERpgShowStep::Words:
        CurrentFrame.Fade = 1.f;
        CurrentFrame.Words = Current->Words;
        CurrentFrame.bWords = true;
        break;
    case ERpgShowStep::FadeIn:
        CurrentFrame.Fade = 1.f - Progress;
        break;
    case ERpgShowStep::Relocate:
        break;
    }
}

TArray<FRpgShowStep> FRpgShowPlayback::Tick(float DeltaSeconds, float FadeSeconds, float WordSeconds,
    TFunctionRef<bool(const FRpgShowStep&)> TryRelocate)
{
    TArray<FRpgShowStep> Finished;
    float Remaining = FMath::Max(0.f, DeltaSeconds);
    // A queue can contain an arbitrary number of instantaneous relocations,
    // but each pass either consumes time or one item.
    while (Current || !Pending.IsEmpty())
    {
        StartNext();
        if (!Current) break;
        if (Current->Kind == ERpgShowStep::Relocate)
        {
            if (!TryRelocate(*Current)) break;
            Current.Reset();
            Elapsed = 0.f;
            continue;
        }

        const float Duration = Current->Kind == ERpgShowStep::Words ? FMath::Max(0.f, WordSeconds) : FMath::Max(0.f, FadeSeconds);
        if (Duration == 0.f)
        {
            Finished.Add(*Current);
            Current.Reset();
            Elapsed = 0.f;
            continue;
        }
        const float Advance = FMath::Min(Remaining, Duration - Elapsed);
        Elapsed += Advance;
        Remaining -= Advance;
        RefreshFrame(FadeSeconds);
        if (Elapsed < Duration) break;

        Finished.Add(*Current);
        Current.Reset();
        Elapsed = 0.f;
    }
    RefreshFrame(FadeSeconds);
    return Finished;
}

bool FRpgShowPlayback::HasRelocation(const FString& Id, const FString& Member) const
{
    const auto Matches = [&](const FRpgShowStep& Step) {
        return Step.Kind == ERpgShowStep::Relocate && Step.Id == Id && Step.Member == Member;
    };
    return (Current && Matches(*Current)) || Pending.ContainsByPredicate(Matches);
}

void FRpgShowPlayback::Reset()
{
    Pending.Reset();
    Current.Reset();
    Elapsed = 0.f;
    CurrentFrame = {};
}
