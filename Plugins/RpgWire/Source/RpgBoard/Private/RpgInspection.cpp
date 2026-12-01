#include "RpgInspection.h"

FString FRpgInspection::Format(bool bFull) const
{
    TArray<FString> Lines{Action + TEXT(" → ") + Target};
    Lines.Add(bAvailable ? TEXT("Available") : Refusal.IsEmpty() ? TEXT("Unavailable") : Refusal);
    if (bFull && !Description.IsEmpty()) Lines.Add(Description);
    for (const auto& Fact : Facts) Lines.Add(Fact.Key + TEXT(": ") + Fact.Value);
    auto Append = [&](const auto& Effects, const FString& Heading) {
        if (!Effects.IsEmpty()) Lines.Add(Heading);
        for (const auto& E : Effects)
        {
            const TCHAR* State = E.State == 1 ? TEXT("Applies") : E.State == 2 ? TEXT("Does not apply") : E.State == 3 ? TEXT("Depends") : TEXT("Unavailable");
            Lines.Add(E.Name + TEXT(" · ") + State + (E.Participation == 2 ? TEXT(" · later choice") : TEXT("")));
            if (!E.Benefit.IsEmpty()) Lines.Add(E.Benefit);
            if (!E.Reason.IsEmpty() && (bFull || E.Benefit.IsEmpty())) Lines.Add(E.Reason);
            if (bFull && !E.Description.IsEmpty()) Lines.Add(E.Description);
            if (bFull && !E.Source.IsEmpty()) Lines.Add(TEXT("Source: ") + E.Source);
        }
    };
    Append(ActorEffects,TEXT("Your effects")); Append(HeldEffects,TEXT("Effects on ") + Target);
    return FString::Join(Lines,TEXT("\n"));
}
