#include "RpgSayAdapter.h"

namespace
{
    constexpr int32 SayVerb = 10;
    FString ReadSay(const std::string& Value) { return FString(UTF8_TO_TCHAR(Value.c_str())); }
}

FRpgSayProjection FRpgSayAdapter::Project(const rpgwire::Afforded& Offer, const TMap<FString, FString>& Drawn, const FString& Selected)
{
    FRpgSayProjection Out;
    for (const auto& Row : Offer.declarations)
    {
        if (Row.verb != SayVerb) continue;
        bool CanBrowse = Row.available;
        for (const auto& Line : Row.lines) CanBrowse |= Line.pending;
        if (!Out.Button) Out.Button = FRpgVerbButton{SayVerb, TEXT("Say"), CanBrowse, CanBrowse ? FString() : ReadSay(Row.why)};
        else if (CanBrowse) { Out.Button->bEnabled = true; Out.Button->Reason.Reset(); }
        for (const auto& Line : Row.lines)
        {
            const FString Member = ReadSay(Line.member);
            const FString* Label = Drawn.Find(Member);
            if (!Label) continue;
            const bool Enabled = Row.available && Line.enabled;
            if (Enabled && !Line.pending) Out.ReplyMembers.Add(Member);
            if (!Enabled && !Line.pending) continue;
            if (!Out.TargetRows.ContainsByPredicate([&](const auto& Target){ return Target.Member == Member; }))
                Out.TargetRows.Add({Member, *Label});
            if (Member != Selected) continue;
            Out.SelectedSpeaker = Member;
            Out.Choices.Add({Member, ReadSay(Line.id), ReadSay(Line.text.empty() ? Line.id : Line.text), Line.revision, Enabled});
        }
    }
    return Out;
}

TOptional<rpgwire::SpeechLine> FRpgSayAdapter::Choose(const rpgwire::Afforded& Offer, const TMap<FString, FString>& Drawn,
    const FString& Selected, const FRpgLineChoice& Choice)
{
    if (Selected.IsEmpty() || Choice.Member != Selected || !Choice.bEnabled || !Drawn.Contains(Selected)) return {};
    // Match the complete current displayed choice, then return the actual offered
    // values. A pending line never commits, even if its enabled bit is also set.
    for (const auto& Row : Offer.declarations)
    {
        if (Row.verb != SayVerb || !Row.available) continue;
        for (const auto& Line : Row.lines)
        {
            if (!Line.enabled || Line.pending) continue;
            const FRpgLineChoice Current{ReadSay(Line.member), ReadSay(Line.id), ReadSay(Line.text.empty() ? Line.id : Line.text), Line.revision, true};
            if (Current == Choice) return Line;
        }
    }
    return {};
}
