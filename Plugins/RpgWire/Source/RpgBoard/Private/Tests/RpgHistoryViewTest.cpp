#if WITH_DEV_AUTOMATION_TESTS
#include "RpgHistoryView.h"
#include "RpgDescribe.h"
#include "RpgSession.h"
#include "Input/Events.h"
#include "Misc/AutomationTest.h"
#include "Widgets/Input/SButton.h"

namespace
{
TSharedPtr<SButton> ButtonAt(SWidget& Widget, int32& Skip)
{
    if (Widget.GetType() == TEXT("SButton") && Skip-- == 0) return StaticCastSharedRef<SButton>(Widget.AsShared());
    if (auto* Children = Widget.GetChildren())
        for (int I = 0; I < Children->Num(); ++I)
            if (auto Found = ButtonAt(*Children->GetChildAt(I), Skip)) return Found;
    return {};
}
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRecentCueTest,"RpgClient.RpgBoard.Panel.RecentCueOpensTheSelectedEntry",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FRecentCueTest::RunTest(const FString&)
{
    auto View = SNew(SRpgHistoryView, nullptr);
    auto Entries = MakeShared<TArray<FRpgStoryEntry>>();
    rpgwire::Act Act; Act.subject = "pedlar"; Act.family = 1; Act.verb = "speak"; Act.act = "speak:123"; Act.display = rpgwire::Act::Kind::Speech;
    for (auto Words : {"First", "Second"}) { Act.words = Words; AppendEvent(*Entries, Act, TEXT("me")); }
    Act.display = rpgwire::Act::Kind::Walk; Act.verb = "move"; Act.subject = "patrol";
    for (int I = 0; I < 5; ++I) AppendEvent(*Entries, Act, TEXT("me"));
    View->Sync(Entries, {TEXT("developer only")}, false);
    TestEqual(TEXT("patrol traffic does not evict the two speech cues"), View->PreviewCount(), 2);
    int32 Skip = 1; // skip the reader title; activate the newest cue, not the end of history
    auto Cue = ButtonAt(*View, Skip);
    if (!TestTrue(TEXT("clickable cue"), Cue.IsValid())) return false;
    Cue->SimulateClick();
    TestEqual(TEXT("reply selected by append identity"), View->SelectedEntry(), 1);
    Act.subject = "me"; AppendEvent(*Entries, Act, TEXT("me")); View->Sync(Entries, {}, false);
    return TestEqual(TEXT("reader stays put on arrival"), View->SelectedEntry(), 1) && !HasAnyErrors();
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLocalEscapeTest,"RpgClient.RpgBoard.Panel.ReaderEscapeIsLocal",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLocalEscapeTest::RunTest(const FString&)
{
    auto View = SNew(SRpgHistoryView, nullptr);
    const FKeyEvent Escape(EKeys::Escape, FModifierKeysState(), 0, false, 0, 0);
    View->Open(INDEX_NONE);
    TestTrue(TEXT("the open reader consumes Esc"), View->OnPreviewKeyDown({}, Escape).IsEventHandled());
    TestFalse(TEXT("reader closed"), View->IsReaderOpen());
    return TestFalse(TEXT("closed reader leaves the next Esc to the seat"), View->OnPreviewKeyDown({}, Escape).IsEventHandled());
}
#endif
