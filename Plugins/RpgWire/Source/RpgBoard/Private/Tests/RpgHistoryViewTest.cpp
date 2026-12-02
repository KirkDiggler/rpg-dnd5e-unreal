#if WITH_DEV_AUTOMATION_TESTS
#include "RpgHistoryView.h"
#include "RpgDescribe.h"
#include "RpgSession.h"
#include "Input/Events.h"
#include "Misc/AutomationTest.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Text/STextBlock.h"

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
// Find a button by the actual words it renders, not a log of a model row.
static TSharedPtr<SButton> SpokenButton(SWidget& Widget, const FString& Line, TSharedPtr<SButton> Parent = {})
{
    if (Widget.GetVisibility() == EVisibility::Collapsed) return {};
    if (Widget.GetType() == TEXT("SButton")) Parent = StaticCastSharedRef<SButton>(Widget.AsShared());
    if (Widget.GetType() == TEXT("STextBlock") && StaticCastSharedRef<STextBlock>(Widget.AsShared())->GetText().ToString().Contains(Line)) return Parent;
    if (auto* Children = Widget.GetChildren()) for (int I=0; I<Children->Num(); ++I)
        if (auto Found = SpokenButton(*Children->GetChildAt(I), Line, Parent)) return Found;
    return {};
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FReadSpeechToast,"RpgClient.RpgBoard.Panel.ReadSpeechWhileAnotherGuardSpeaks",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FReadSpeechToast::RunTest(const FString&)
{
    auto View = SNew(SRpgHistoryView, nullptr);
    auto Rows = MakeShared<TArray<FRpgStoryEntry>>();
    rpgwire::Act Act; Act.display = rpgwire::Act::Kind::Speech; Act.subject_name="Guard";
    auto Say = [&](const char* Line) { Act.words=Line; AppendEvent(*Rows,Act,TEXT("me")); View->Sync(Rows,{},false); };
    Say("Old words"); // already present in the history bound to the view
    TestFalse(TEXT("old snapshot is not a new toast"),SpokenButton(*View,TEXT("Old words")).IsValid());
    Act.catch_up=true; Say("Replayed after binding");
    TestFalse(TEXT("replayed speech stays out of live toast queue"),SpokenButton(*View,TEXT("Replayed after binding")).IsValid());
    TestTrue(TEXT("replayed words retained in history"),Rows->Last().Sentence.Contains(TEXT("Replayed after binding")));
    Act.catch_up=false; Say("State your business"); auto First=SpokenButton(*View,TEXT("State your business"));
    if (!TestTrue(TEXT("actual spoken words on a readable button"),First.IsValid())) return false;
    First->OnMouseEnter({},FPointerEvent()); Say("Keep to the road");
    View->Tick({},100.,60.f);
    TestTrue(TEXT("hover preserves the same widget across arrivals and timeout"),SpokenButton(*View,TEXT("State your business"))==First);
    First->OnMouseLeave(FPointerEvent()); View->Tick({},101.,0.1f);
    TestTrue(TEXT("leaving resumes, not instantly overdue"),SpokenButton(*View,TEXT("State your business"))==First);
    View->Tick({},200.,60.f); auto Next=SpokenButton(*View,TEXT("Keep to the road"));
    if (!TestTrue(TEXT("next speech gets its turn"),Next.IsValid())) return false;
    Say("Third guard, same name"); // newer than the clicked line
    Next->SimulateClick(); TestEqual(TEXT("details belong to the clicked line"),View->SelectedEntry(),3);
    View->Sync(MakeShared<TArray<FRpgStoryEntry>>(),{},false);
    return TestFalse(TEXT("no old speech on seat reset"),SpokenButton(*View,TEXT("Keep to the road")).IsValid()) && !HasAnyErrors();
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FReplyToastTest,"RpgBoard.Say.ReplyBelongsToThisLiveHailAndCurrentOffer",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FReplyToastTest::RunTest(const FString&)
{
    auto View=SNew(SRpgHistoryView,nullptr); auto Rows=MakeShared<TArray<FRpgStoryEntry>>();
    FString Chosen; View->OnReply=[&](const FString& Member){ Chosen=Member; };
    rpgwire::Act A; A.display=rpgwire::Act::Kind::Speech; A.subject_name="Guard"; A.words="Halt";
    A.member_address=true; A.subject="door"; A.target="elsewhere";
    auto Sync=[&](TSet<FString> Offers){ View->Sync(Rows,{},false,Offers); };
    auto Append=[&]{ AppendEvent(*Rows,A,TEXT("me")); };
    Sync({}); Append(); Sync({TEXT("door")});
    TestFalse(TEXT("overheard has no reply even with an offer"),SpokenButton(*View,TEXT("Reply")).IsValid());
    View->Tick({},10.,10.f); A.target="me"; A.catch_up=true; Append(); Sync({TEXT("door")});
    TestFalse(TEXT("catch-up has no reply"),SpokenButton(*View,TEXT("Reply")).IsValid());
    A.catch_up=false; Append(); Sync({TEXT("bench")});
    TestFalse(TEXT("other Guard has no claim on this hail"),SpokenButton(*View,TEXT("Reply")).IsValid());
    Sync({TEXT("door")}); auto Button=SpokenButton(*View,TEXT("Reply"));
    if (!TestTrue(TEXT("late offer enables the addressed speaker's Reply"),Button.IsValid())) return false;
    Sync({}); Button->SimulateClick(); TestTrue(TEXT("withdrawn button inert"),Chosen.IsEmpty());
    Sync({TEXT("door")}); Button->SimulateClick(); TestEqual(TEXT("opens only door"),Chosen,FString(TEXT("door")));
    Chosen.Reset(); Rows=MakeShared<TArray<FRpgStoryEntry>>(); Sync({}); Append(); Sync({TEXT("door")});
    Button->SimulateClick(); TestTrue(TEXT("stale widget from earlier seat inert"),Chosen.IsEmpty());
    return !HasAnyErrors();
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
