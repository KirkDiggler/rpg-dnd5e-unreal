#if WITH_DEV_AUTOMATION_TESTS
#include "RpgHistoryView.h"
#include "RpgDescribe.h"
#include "RpgSession.h"
#include "Input/Events.h"
#include "Framework/Application/SlateApplication.h"
#include "Layout/ArrangedChildren.h"
#include "Misc/AutomationTest.h"
#include "Misc/OutputDevice.h"
#include "Misc/OutputDeviceRedirector.h"
#include "Misc/ScopeLock.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/SWindow.h"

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
    auto View = SNew(SRpgHistoryView);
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
    if (Widget.GetVisibility() == EVisibility::Collapsed || Widget.GetVisibility() == EVisibility::Hidden) return {};
    if (Widget.GetType() == TEXT("SButton")) Parent = StaticCastSharedRef<SButton>(Widget.AsShared());
    if (Widget.GetType() == TEXT("STextBlock") && StaticCastSharedRef<STextBlock>(Widget.AsShared())->GetText().ToString().Contains(Line)) return Parent;
    if (auto* Children = Widget.GetChildren()) for (int I=0; I<Children->Num(); ++I)
        if (auto Found = SpokenButton(*Children->GetChildAt(I), Line, Parent)) return Found;
    return {};
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FReadSpeechToast,"RpgClient.RpgBoard.Panel.ReadSpeechWhileAnotherGuardSpeaks",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FReadSpeechToast::RunTest(const FString&)
{
    auto View = SNew(SRpgHistoryView);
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
    TestTrue(TEXT("new speech appears immediately while hovered"),SpokenButton(*View,TEXT("Keep to the road")).IsValid());
    View->Tick({},100.,60.f);
    TestTrue(TEXT("hover preserves the same widget across arrivals and timeout"),SpokenButton(*View,TEXT("State your business"))==First);
    First->OnMouseLeave(FPointerEvent()); View->Tick({},101.,0.1f);
    TestTrue(TEXT("leaving resumes, not instantly overdue"),SpokenButton(*View,TEXT("State your business"))==First);
    Say("Third guard, same name"); // newer than the clicked line
    auto Next=SpokenButton(*View,TEXT("Third guard, same name"));
    if (!TestTrue(TEXT("new speech appears without timer"),Next.IsValid())) return false;
    Next->SimulateClick(); TestEqual(TEXT("details belong to the clicked line"),View->SelectedEntry(),4);
    View->Sync(MakeShared<TArray<FRpgStoryEntry>>(),{},false);
    return TestFalse(TEXT("no old speech on seat reset"),SpokenButton(*View,TEXT("Keep to the road")).IsValid()) && !HasAnyErrors();
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FReplyToastTest,"RpgBoard.Say.ReplyBelongsToThisLiveHailAndCurrentOffer",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FReplyToastTest::RunTest(const FString&)
{
    auto View=SNew(SRpgHistoryView); auto Rows=MakeShared<TArray<FRpgStoryEntry>>();
    FString Chosen; View->OnReply=[&](const FString& Member){ Chosen=Member; };
    rpgwire::Act A; A.display=rpgwire::Act::Kind::Speech; A.subject_name="Guard"; A.words="Halt";
    A.member_address=true; A.subject="door"; A.target="elsewhere";
    auto Sync=[&](TSet<FString> Offers){ View->Sync(Rows,{},false,Offers); };
    auto Append=[&]{ AppendEvent(*Rows,A,TEXT("me")); };
    Sync({}); Append(); Sync({TEXT("door")});
    TestFalse(TEXT("overheard has no reply even with an offer"),SpokenButton(*View,TEXT("Reply")).IsValid());
    A.target="me"; A.words="Earlier live hail"; Append(); Sync({TEXT("door")});
    auto StaleSpeech=SpokenButton(*View,TEXT("Earlier live hail"));
    auto StaleReply=SpokenButton(*View,TEXT("Reply"));
    if (!TestTrue(TEXT("earlier live buttons exist"),StaleSpeech.IsValid() && StaleReply.IsValid())) return false;
    View->Tick({},10.,10.f); A.catch_up=true; A.words="Old addressed hail"; Append(); Sync({TEXT("door")});
    TestFalse(TEXT("reader remains closed during catch-up"),View->IsReaderOpen());
    TestFalse(TEXT("catch-up has no live toast"),SpokenButton(*View,TEXT("Old addressed hail")).IsValid());
    TestFalse(TEXT("catch-up has no reply despite matching offer"),SpokenButton(*View,TEXT("Reply")).IsValid());
    StaleSpeech->SimulateClick(); StaleReply->SimulateClick();
    TestFalse(TEXT("expired live callback cannot open reader during catch-up"),View->IsReaderOpen());
    TestTrue(TEXT("expired reply callback cannot act during catch-up"),Chosen.IsEmpty());
    A.words="Halt";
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
// Collect visible text in actual Slate child order, without waiting for a tick.
static void VisibleText(SWidget& Widget, TArray<FString>& Text)
{
    if (Widget.GetVisibility() == EVisibility::Collapsed || Widget.GetVisibility() == EVisibility::Hidden) return;
    if (Widget.GetType() == TEXT("STextBlock")) Text.Add(StaticCastSharedRef<STextBlock>(Widget.AsShared())->GetText().ToString());
    if (auto* Children = Widget.GetChildren()) for (int32 I=0; I<Children->Num(); ++I) VisibleText(*Children->GetChildAt(I),Text);
}
static TSharedPtr<SScrollBox> ReaderList(SWidget& Widget)
{
    if (Widget.GetVisibility() == EVisibility::Collapsed || Widget.GetVisibility() == EVisibility::Hidden) return {};
    if (Widget.GetType() == TEXT("SScrollBox")) return StaticCastSharedRef<SScrollBox>(Widget.AsShared());
    if (auto* Children = Widget.GetChildren()) for (int32 I=0; I<Children->Num(); ++I)
        if (auto Found=ReaderList(*Children->GetChildAt(I))) return Found;
    return {};
}
static TSharedPtr<SButton> ReplyFor(SWidget& Widget, const FString& Line)
{
    if (Widget.GetVisibility() == EVisibility::Collapsed || Widget.GetVisibility() == EVisibility::Hidden) return {};
    auto* Children = Widget.GetChildren();
    if (!Children) return {};
    if (Widget.GetType() == TEXT("SVerticalBox") && Children->Num() == 2 &&
        Children->GetChildAt(0)->GetType() == TEXT("SButton") && Children->GetChildAt(1)->GetType() == TEXT("SButton") &&
        SpokenButton(*Children->GetChildAt(0),Line))
        return SpokenButton(*Children->GetChildAt(1),TEXT("Reply"));
    for (int32 I=0; I<Children->Num(); ++I) if (auto Button=ReplyFor(*Children->GetChildAt(I),Line)) return Button;
    return {};
}
static bool ArrangedPosition(SWidget& Root, const FGeometry& Geometry, const SWidget& Target, FVector2D& Position)
{
    if (&Root == &Target) { Position = Geometry.GetAbsolutePosition(); return true; }
    FArrangedChildren Children(EVisibility::Visible);
    Root.ArrangeChildren(Geometry, Children);
    for (int32 I=0; I<Children.Num(); ++I)
        if (ArrangedPosition(Children[I].Widget.Get(),Children[I].Geometry,Target,Position)) return true;
    return false;
}
static bool PositionOf(SWidget& Root, const SWidget& Target, FVector2D& Position)
{
    Root.SlatePrepass(1.f);
    return ArrangedPosition(Root,FGeometry::MakeRoot(FVector2D(800,1200),FSlateLayoutTransform()),Target,Position);
}
// Resolve the button at a fixed physical coordinate from the current arranged tree.
// The click below is dispatched to this hit result, never to the saved cue widget.
static TSharedPtr<SButton> HitButton(SWidget& Root, const FGeometry& Geometry, const FVector2D& Point)
{
    if (!Geometry.IsUnderLocation(Point)) return {};
    FArrangedChildren Children(EVisibility::Visible);
    Root.ArrangeChildren(Geometry, Children);
    for (int32 I=Children.Num()-1; I>=0; --I)
        if (auto Hit=HitButton(Children[I].Widget.Get(),Children[I].Geometry,Point)) return Hit;
    return Root.GetType()==TEXT("SButton") ? StaticCastSharedRef<SButton>(Root.AsShared()) : TSharedPtr<SButton>();
}
static FGeometry DesiredRoot(SWidget& Root)
{
    Root.SlatePrepass(1.f);
    return FGeometry::MakeRoot(Root.GetDesiredSize(),FSlateLayoutTransform());
}
static TSharedPtr<SButton> HitAt(SWidget& Root, const FVector2D& Point)
{
    return HitButton(Root,DesiredRoot(Root),Point);
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStableCueHitTest,"RpgBoard.History.StationaryCueHit",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FStableCueHitTest::RunTest(const FString&)
{
    for (bool Arrival : {false,true})
    {
        auto View=SNew(SRpgHistoryView); auto Rows=MakeShared<TArray<FRpgStoryEntry>>();
        View->Sync(Rows,{},false);
        rpgwire::Act A; A.display=rpgwire::Act::Kind::Speech; A.subject="first"; A.subject_name="First"; A.words="First speech";
        AppendEvent(*Rows,A,TEXT("me")); View->Sync(Rows,{},false);
        auto Cue=SpokenButton(*View,TEXT("First   ·   Speech"));
        if (!TestTrue(TEXT("initial recent cue"),Cue.IsValid())) return false;
        FVector2D Position;
        if (!TestTrue(TEXT("cue has arranged geometry"),ArrangedPosition(*View,DesiredRoot(*View),*Cue,Position))) return false;
        // Near the right edge too: the compact panel must not narrow on expiry.
        Position += FVector2D(View->GetDesiredSize().X - 30.f,5.f);
        if (!TestTrue(TEXT("original coordinate hits intended cue"),HitAt(*View,Position)==Cue)) return false;
        Cue->OnMouseEnter({},FPointerEvent());
        if (Arrival)
        {
            A.subject="second"; A.subject_name="Second"; A.words="Incoming speech";
            AppendEvent(*Rows,A,TEXT("me")); View->Sync(Rows,{},false);
            TestTrue(TEXT("new speech is released while cue is hovered"),SpokenButton(*View,TEXT("Incoming speech")).IsValid());
            A.subject="third"; A.subject_name="Third"; A.words="Another incoming speech";
            AppendEvent(*Rows,A,TEXT("me")); View->Sync(Rows,{},false);
        }
        else View->Tick({},20.,20.f);
        auto Hit=HitAt(*View,Position);
        TestTrue(Arrival ? TEXT("arrival keeps original coordinate on cue") : TEXT("expiry keeps original coordinate on cue"),Hit==Cue);
        if (Hit) Hit->SimulateClick();
        TestEqual(TEXT("coordinate click selects original entry"),View->SelectedEntry(),0);
    }
    {
        auto View=SNew(SRpgHistoryView); auto Rows=MakeShared<TArray<FRpgStoryEntry>>();
        View->Sync(Rows,{},false);
        rpgwire::Act A; A.display=rpgwire::Act::Kind::Speech; A.subject="first"; A.subject_name="First"; A.words="One";
        AppendEvent(*Rows,A,TEXT("me")); View->Sync(Rows,{},false);
        auto Old=SpokenButton(*View,TEXT("First   ·   Speech"));
        if (!TestTrue(TEXT("old cue exists"),Old.IsValid())) return false;
        Old->OnMouseEnter({},FPointerEvent());
        A.subject="second"; A.subject_name="Second"; A.words="Two";
        AppendEvent(*Rows,A,TEXT("me")); View->Sync(Rows,{},false);
        TestFalse(TEXT("new cue waits while original is targeted"),SpokenButton(*View,TEXT("Second   ·   Speech")).IsValid());
        Old->OnMouseLeave(FPointerEvent()); View->Tick({},1.,0.f);
        TestTrue(TEXT("newest cue appears after leaving"),SpokenButton(*View,TEXT("Second   ·   Speech")).IsValid());
        int32 Skip=1; // speech buttons follow the compact history controls
        auto Newest=ButtonAt(*View,Skip);
        TestTrue(TEXT("normal order returns newest first"),Newest==SpokenButton(*View,TEXT("Second   ·   Speech")));
        Old->SimulateClick(); TestFalse(TEXT("replaced cue callback is inert"),View->IsReaderOpen());
        auto Stale=Newest;
        auto StaleTitle=SpokenButton(*View,TEXT("Just happened"));
        View->Sync(MakeShared<TArray<FRpgStoryEntry>>(),{},false);
        Stale->SimulateClick(); TestFalse(TEXT("cue from another seat cannot open reader"),View->IsReaderOpen());
        if (StaleTitle) StaleTitle->SimulateClick();
        TestFalse(TEXT("title from another seat cannot open reader"),View->IsReaderOpen());
    }
    return !HasAnyErrors();
}
// Capture the actual QA log, not just the backing indices.
class FPreviewLogCapture : public FOutputDevice
{
public:
    TArray<FString> Lines;
    FCriticalSection Mutex;
    bool CanBeUsedOnAnyThread() const override { return true; }
    bool CanBeUsedOnMultipleThreads() const override { return true; }
    void Serialize(const TCHAR* Message, ELogVerbosity::Type, const FName& Category) override
    {
        if (Category == TEXT("LogRpgPlay") && FString(Message).StartsWith(TEXT("EVENTS show ")))
        {
            FScopeLock Lock(&Mutex);
            Lines.Add(Message);
        }
    }
};
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDisplayedCueReportTest,"RpgBoard.History.DisplayedCueReport",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FDisplayedCueReportTest::RunTest(const FString&)
{
    auto View=SNew(SRpgHistoryView); auto Rows=MakeShared<TArray<FRpgStoryEntry>>();
    View->Sync(Rows,{},false);
    rpgwire::Act A; A.display=rpgwire::Act::Kind::Speech;
    auto Say=[&](const char* Name, const char* Words) {
        A.subject=Name; A.subject_name=Name; A.words=Words; AppendEvent(*Rows,A,TEXT("me")); View->Sync(Rows,{},false);
    };
    auto Logged=[&] {
        FPreviewLogCapture Capture; GLog->AddOutputDevice(&Capture); View->LogPreview(); GLog->RemoveOutputDevice(&Capture);
        return Capture.Lines;
    };
    Say("First","First words");
    auto Old=SpokenButton(*View,TEXT("First   ·   Speech"));
    if (!TestTrue(TEXT("first cue is displayed"),Old.IsValid())) return false;
    Old->OnMouseEnter({},FPointerEvent());
    Say("Second","Second words");
    TestEqual(TEXT("pending arrival count matches one displayed cue"),View->PreviewCount(),1);
    auto Lines=Logged();
    TestEqual(TEXT("pending arrival logs one displayed cue"),Lines.Num(),1);
    TestTrue(TEXT("pending log describes old cue"),Lines.Num()==1 && Lines[0].Contains(TEXT("First words")));
    Old->OnMouseLeave(FPointerEvent()); View->Tick({},1.,0.f);
    TestEqual(TEXT("release reports both displayed cues"),View->PreviewCount(),2);
    Lines=Logged();
    TestTrue(TEXT("release logs newest first"),Lines.Num()==2 && Lines[0].Contains(TEXT("Second words")) && Lines[1].Contains(TEXT("First words")));
    auto Second=SpokenButton(*View,TEXT("Second   ·   Speech"));
    if (!TestTrue(TEXT("second cue displayed"),Second.IsValid())) return false;
    Second->OnMouseEnter({},FPointerEvent());
    Say("Third","Third words"); Say("Fourth","Fourth words"); Say("Fifth","Fifth words");
    Lines=Logged();
    TestTrue(TEXT("full pending replacement still logs the old widgets"),View->PreviewCount()==2 && Lines.Num()==2 && Lines[0].Contains(TEXT("Second words")) && Lines[1].Contains(TEXT("First words")));
    Rows=MakeShared<TArray<FRpgStoryEntry>>(); View->Sync(Rows,{},false);
    TestEqual(TEXT("seat reset removes pending and displayed cues"),View->PreviewCount(),0);
    TestEqual(TEXT("seat reset logs no old cues"),Logged().Num(),0);
    Say("New","New seat words");
    TestEqual(TEXT("new seat compact cue reported"),View->PreviewCount(),1);
    View->Open(0);
    TestEqual(TEXT("open reader has no compact cues"),View->PreviewCount(),0);
    TestEqual(TEXT("open reader logs no compact cues"),Logged().Num(),0);
    View->CloseReader();
    Lines=Logged();
    TestEqual(TEXT("closing reader reports one compact cue"),View->PreviewCount(),1);
    TestEqual(TEXT("closing reader logs one compact cue"),Lines.Num(),1);
    TestTrue(TEXT("closing reader logs the new seat cue"),Lines.Num()==1 && Lines[0].Contains(TEXT("New seat words")));
    return !HasAnyErrors();
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTrailingSpeechTest,"RpgBoard.Say.TrailingBurstAndHover",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FTrailingSpeechTest::RunTest(const FString&)
{
    auto View=SNew(SRpgHistoryView); auto Rows=MakeShared<TArray<FRpgStoryEntry>>();
    View->Sync(Rows,{},false);
    rpgwire::Act A; A.display=rpgwire::Act::Kind::Speech; A.subject="me"; A.subject_name="You"; A.words="My question";
    AppendEvent(*Rows,A,TEXT("me"));
    A.subject="door"; A.subject_name="Guard"; A.member_address=true; A.target="me"; A.words="The answer";
    AppendEvent(*Rows,A,TEXT("me")); View->Sync(Rows,{},false,{TEXT("door")});
    TArray<FString> Text; VisibleText(*View,Text);
    int32 Own=Text.IndexOfByPredicate([](const FString& S){ return S.Contains(TEXT("My question")); });
    int32 Answer=Text.IndexOfByPredicate([](const FString& S){ return S.Contains(TEXT("The answer")); });
    TestTrue(TEXT("own speech and answer rendered in delivery order without ticking"),Own != INDEX_NONE && Answer > Own);
    TestFalse(TEXT("own words do not have a Reply"),ReplyFor(*View,TEXT("My question")).IsValid());
    auto DoorReply=ReplyFor(*View,TEXT("The answer"));
    if (!TestTrue(TEXT("answer has its own current Reply"),DoorReply.IsValid())) return false;
    FString Chosen; View->OnReply=[&](const FString& Member){ Chosen=Member; };
    DoorReply->OnMouseEnter({},FPointerEvent());
    FVector2D Before, After;
    TestTrue(TEXT("hovered Reply is arranged"),PositionOf(*View,*DoorReply,Before));
    A.subject="bench"; A.words="Another answer"; AppendEvent(*Rows,A,TEXT("me"));
    View->Sync(Rows,{},false,{TEXT("door"),TEXT("bench")});
    auto BenchReply=ReplyFor(*View,TEXT("Another answer"));
    TestTrue(TEXT("hovered Reply widget survives new answer"),ReplyFor(*View,TEXT("The answer"))==DoorReply);
    TestTrue(TEXT("hovered Reply remains arranged"),PositionOf(*View,*DoorReply,After));
    TestEqual(TEXT("append does not move hovered Reply"),After,Before);
    DoorReply->SimulateClick(); TestEqual(TEXT("hovered Reply keeps its member"),Chosen,FString(TEXT("door")));
    if (!TestTrue(TEXT("other answer has its own Reply"),BenchReply.IsValid())) return false;
    BenchReply->SimulateClick(); TestEqual(TEXT("other Reply selects its member"),Chosen,FString(TEXT("bench")));
    A.words="Another arrival"; AppendEvent(*Rows,A,TEXT("me")); View->Sync(Rows,{},false,{TEXT("door"),TEXT("bench")});
    View->Tick({},1.,9.f);
    TestTrue(TEXT("hovered Reply survives eviction and expiry"),PositionOf(*View,*DoorReply,After));
    TestEqual(TEXT("eviction and expiry do not move hovered Reply"),After,Before);
    DoorReply->OnMouseLeave(FPointerEvent());
    auto AnswerButton=SpokenButton(*View,TEXT("The answer"));
    if (!TestTrue(TEXT("answer button"),AnswerButton.IsValid())) return false;
    AnswerButton->OnMouseEnter({},FPointerEvent());
    for (int I=0; I<12; ++I) { A.words="Burst " + std::to_string(I); AppendEvent(*Rows,A,TEXT("me")); }
    View->Sync(Rows,{},false,{TEXT("door")});
    TestTrue(TEXT("hovered widget retained"),SpokenButton(*View,TEXT("The answer"))==AnswerButton);
    TestTrue(TEXT("newest burst line shown"),SpokenButton(*View,TEXT("Burst 11")).IsValid());
    TestFalse(TEXT("middle burst evicted"),SpokenButton(*View,TEXT("Burst 5")).IsValid());
    View->Tick({},10.,9.f);
    TestFalse(TEXT("rows age out independently"),SpokenButton(*View,TEXT("Burst 11")).IsValid());
    TestTrue(TEXT("hovered row's reading time was protected"),SpokenButton(*View,TEXT("The answer")).IsValid());
    AnswerButton->OnMouseLeave(FPointerEvent()); View->Tick({},20.,9.f);
    TestFalse(TEXT("silence remains silent after expiry"),SpokenButton(*View,TEXT("The answer")).IsValid());
    AnswerButton->SimulateClick(); TestFalse(TEXT("evicted stale click cannot open history"),View->IsReaderOpen());
    auto History=SpokenButton(*View,TEXT("Just happened"));
    if (!TestTrue(TEXT("Just happened button"),History.IsValid())) return false;
    History->SimulateClick();
    if (!TestTrue(TEXT("Just happened opens the reader"),View->IsReaderOpen())) return false;
    auto List=ReaderList(*View);
    if (!TestTrue(TEXT("visible history reader list"),List.IsValid())) return false;
    Text.Reset(); VisibleText(*List,Text);
    const int32 Burst4=Text.IndexOfByKey((*Rows)[8].Sentence);
    const int32 Burst5=Text.IndexOfByKey((*Rows)[9].Sentence);
    const int32 Burst6=Text.IndexOfByKey((*Rows)[10].Sentence);
    TestTrue(TEXT("reader contains the exact evicted Burst 5 utterance"),Burst5 != INDEX_NONE);
    TestTrue(TEXT("reader preserves burst delivery order"),Burst4 != INDEX_NONE && Burst5 > Burst4 && Burst6 > Burst5);
    return !HasAnyErrors();
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLocalEscapeTest,"RpgClient.RpgBoard.Panel.ReaderEscapeIsLocal",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLocalEscapeTest::RunTest(const FString&)
{
    auto View = SNew(SRpgHistoryView);
    const FKeyEvent Escape(EKeys::Escape, FModifierKeysState(), 0, false, 0, 0);
    View->Open(INDEX_NONE);
    TestTrue(TEXT("the open reader consumes Esc"), View->OnPreviewKeyDown({}, Escape).IsEventHandled());
    TestFalse(TEXT("reader closed"), View->IsReaderOpen());
    return TestFalse(TEXT("closed reader leaves the next Esc to the seat"), View->OnPreviewKeyDown({}, Escape).IsEventHandled());
}

template <typename T> static void MarkGenericHearing(T& Act)
{
    if constexpr (requires { Act.generic_hearing = true; }) Act.generic_hearing = true;
}
static TSharedPtr<SCheckBox> FindCheckbox(SWidget& Widget)
{
    if (Widget.GetType() == TEXT("SCheckBox")) return StaticCastSharedRef<SCheckBox>(Widget.AsShared());
    if (auto* Children = Widget.GetChildren()) for (int32 I=0; I<Children->Num(); ++I)
        if (auto Found=FindCheckbox(*Children->GetChildAt(I))) return Found;
    return {};
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHistoryFilterTest,"RpgBoard.History.SeatFilterAndExactPreview",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FHistoryFilterTest::RunTest(const FString&)
{
    auto View=SNew(SRpgHistoryView); auto Rows=MakeShared<TArray<FRpgStoryEntry>>();
    rpgwire::Act Wait; Wait.display=rpgwire::Act::Kind::Stay; Wait.subject="me"; Wait.verb="wait";
    AppendEvent(*Rows,Wait,TEXT("me"));
    rpgwire::Act Hear; Hear.display=rpgwire::Act::Kind::Speech; Hear.text="You hear a voice"; MarkGenericHearing(Hear);
    AppendEvent(*Rows,Hear,TEXT("me"));
    rpgwire::Act Speech; Speech.display=rpgwire::Act::Kind::Speech; Speech.words="Anonymous words"; Speech.catch_up=true;
    AppendEvent(*Rows,Speech,TEXT("me"));
    Speech.subject="guard"; Speech.target="me"; Speech.member_address=true; Speech.words="Addressed hail";
    AppendEvent(*Rows,Speech,TEXT("me"));
    rpgwire::Act Move; Move.display=rpgwire::Act::Kind::Relocate; Move.words="The stairs turn"; Move.subject="me";
    AppendEvent(*Rows,Move,TEXT("me"));
    Hear.subject_name="Late routine voice"; AppendEvent(*Rows,Hear,TEXT("me"));
    View->Sync(Rows,{},false,{TEXT("guard")});
    TestEqual(TEXT("hidden rows are not preview cues"),View->PreviewCount(),3);
    TestFalse(TEXT("late routine cue is absent"),SpokenButton(*View,TEXT("Late routine voice")).IsValid());
    TestTrue(TEXT("anonymous speech remains a shortcut"),SpokenButton(*View,TEXT("Someone   ·   Speech")).IsValid());
    TestTrue(TEXT("addressed speech remains a shortcut"),SpokenButton(*View,TEXT("guard   ·   Speech")).IsValid());
    auto Cue=SpokenButton(*View,TEXT("Relocation"));
    if (!TestTrue(TEXT("relocation preview"),Cue.IsValid())) return false;
    Cue->SimulateClick(); TestEqual(TEXT("preview opens exact original index"),View->SelectedEntry(),4);
    auto List=ReaderList(*View); if (!TestTrue(TEXT("reader list"),List.IsValid())) return false;
    TArray<FString> Text; VisibleText(*List,Text);
    TestFalse(TEXT("wait hidden"),Text.Contains((*Rows)[0].Sentence));
    TestFalse(TEXT("generic hearing hidden"),Text.Contains((*Rows)[1].Sentence));
    TestTrue(TEXT("anonymous disclosed words retained"),Text.Contains((*Rows)[2].Sentence));
    TestTrue(TEXT("addressed hail retained"),Text.Contains((*Rows)[3].Sentence));
    TestTrue(TEXT("authored relocation retained"),Text.Contains((*Rows)[4].Sentence));
    AppendEvent(*Rows,Wait,TEXT("me")); Speech.words="Appended words"; AppendEvent(*Rows,Speech,TEXT("me")); View->Sync(Rows,{},false,{TEXT("guard")});
    Text.Reset(); VisibleText(*List,Text);
    TestEqual(TEXT("only appended words appear"),Text.FilterByPredicate([&](const FString& S){return S==(*Rows)[0].Sentence;}).Num(),0);
    TestTrue(TEXT("open reader appends visible row"),Text.Contains((*Rows).Last().Sentence));
    auto Check=FindCheckbox(*View); if (!TestTrue(TEXT("show all checkbox"),Check.IsValid())) return false;
    Check->ToggleCheckedState(); List=ReaderList(*View); Text.Reset(); VisibleText(*List,Text);
    int32 W=Text.IndexOfByKey((*Rows)[0].Sentence), H=Text.IndexOfByKey((*Rows)[1].Sentence), A=Text.IndexOfByKey((*Rows)[2].Sentence);
    TestTrue(TEXT("restores original order"),W!=INDEX_NONE && H>W && A>H);
    TestEqual(TEXT("selection stays original"),View->SelectedEntry(),4);
    Check=FindCheckbox(*View); Check->ToggleCheckedState(); List=ReaderList(*View); Text.Reset(); VisibleText(*List,Text);
    TestFalse(TEXT("round trip hides wait again"),Text.Contains((*Rows)[0].Sentence));
    auto NewRows=MakeShared<TArray<FRpgStoryEntry>>(); AppendEvent(*NewRows,Wait,TEXT("me")); View->Sync(NewRows,{},false);
    TestFalse(TEXT("new seat closes reader"),View->IsReaderOpen());
    View->Open(INDEX_NONE); List=ReaderList(*View); Text.Reset(); VisibleText(*List,Text);
    TestFalse(TEXT("new seat starts filtered"),Text.Contains((*NewRows)[0].Sentence));
    TestTrue(TEXT("hidden-only state is explained"),Text.Contains(TEXT("No events to show.")));
    Check=FindCheckbox(*View); Check->ToggleCheckedState(); List=ReaderList(*View); Text.Reset(); VisibleText(*List,Text);
    TestTrue(TEXT("hidden-only history can be revealed"),Text.Contains((*NewRows)[0].Sentence));
    View->Sync(MakeShared<TArray<FRpgStoryEntry>>(),{},false); View->Open(INDEX_NONE);
    List=ReaderList(*View); Text.Reset(); VisibleText(*List,Text);
    TestTrue(TEXT("empty history has its own message"),Text.Contains(TEXT("No story yet.")));
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRoutineHearingToastTest,"RpgBoard.History.LiveHearingAndDisclosedWords",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FRoutineHearingToastTest::RunTest(const FString&)
{
    auto View=SNew(SRpgHistoryView); auto Rows=MakeShared<TArray<FRpgStoryEntry>>();
    View->Sync(Rows,{},false,{TEXT("guard")});
    rpgwire::Act Hear; Hear.display=rpgwire::Act::Kind::Speech; Hear.text="You hear a voice"; MarkGenericHearing(Hear);
    AppendEvent(*Rows,Hear,TEXT("me")); View->Sync(Rows,{},false,{TEXT("guard")});
    TestTrue(TEXT("generic hearing is retained and routine"),Rows->Num()==1 && (*Rows)[0].bRoutine);
    TestFalse(TEXT("generic hearing is not a live speech button"),SpokenButton(*View,(*Rows)[0].Sentence).IsValid());
    rpgwire::Act Speech; Speech.display=rpgwire::Act::Kind::Speech; Speech.words="Disclosed anonymous words";
    AppendEvent(*Rows,Speech,TEXT("me")); View->Sync(Rows,{},false,{TEXT("guard")});
    auto Anonymous=SpokenButton(*View,TEXT("Disclosed anonymous words"));
    if (!TestTrue(TEXT("anonymous words have a live button"),Anonymous.IsValid())) return false;
    Anonymous->SimulateClick(); TestEqual(TEXT("anonymous words open exact row"),View->SelectedEntry(),1);
    View->CloseReader();
    Speech.subject="guard"; Speech.target="me"; Speech.member_address=true; Speech.words="Disclosed addressed words";
    AppendEvent(*Rows,Speech,TEXT("me")); View->Sync(Rows,{},false,{TEXT("guard")});
    auto Addressed=SpokenButton(*View,TEXT("Disclosed addressed words"));
    if (!TestTrue(TEXT("addressed words have a live button"),Addressed.IsValid())) return false;
    TestTrue(TEXT("addressed words offer reply"),ReplyFor(*View,TEXT("Disclosed addressed words")).IsValid());
    Addressed->SimulateClick(); TestEqual(TEXT("addressed words open exact row"),View->SelectedEntry(),2);
    auto List=ReaderList(*View); if (!TestTrue(TEXT("reader list"),List.IsValid())) return false;
    TArray<FString> Text; VisibleText(*List,Text);
    TestFalse(TEXT("default reader hides generic hearing"),Text.Contains((*Rows)[0].Sentence));
    auto Check=FindCheckbox(*View); if (!TestTrue(TEXT("show all checkbox"),Check.IsValid())) return false;
    Check->ToggleCheckedState(); Text.Reset(); VisibleText(*List,Text);
    TestTrue(TEXT("show all retains generic hearing"),Text.Contains((*Rows)[0].Sentence));
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHistoryNonRoutineTest,"RpgBoard.History.NonRoutineStoriesRemainVisible",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FHistoryNonRoutineTest::RunTest(const FString&)
{
    auto View=SNew(SRpgHistoryView); auto Rows=MakeShared<TArray<FRpgStoryEntry>>();
    rpgwire::Act A; A.display=rpgwire::Act::Kind::Narration; A.words="A bell tolls"; AppendEvent(*Rows,A,TEXT("me"));
    A={}; A.subject="guard"; A.verb="move"; A.text="Guard cannot pass"; AppendEvent(*Rows,A,TEXT("me"));
    A={}; A.display=rpgwire::Act::Kind::Stay; A.subject="guard"; A.text="Guard stays to protect you"; AppendEvent(*Rows,A,TEXT("me"));
    A={}; A.display=rpgwire::Act::Kind::Speech; A.subject="guard"; AppendEvent(*Rows,A,TEXT("me"));
    A={}; A.display=rpgwire::Act::Kind::Speech; A.target="me"; AppendEvent(*Rows,A,TEXT("me"));
    View->Sync(Rows,{},false); View->Open(INDEX_NONE); auto List=ReaderList(*View);
    if (!TestTrue(TEXT("reader"),List.IsValid())) return false;
    TArray<FString> Text; VisibleText(*List,Text);
    for (const auto& Row : *Rows) TestTrue(*FString::Printf(TEXT("visible: %s"),*Row.Sentence),Text.Contains(Row.Sentence));
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHistoryFilterFocusTest,"RpgBoard.History.CheckboxRetainsKeyboardFocus",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FHistoryFilterFocusTest::RunTest(const FString&)
{
    auto View=SNew(SRpgHistoryView); auto Window=SNew(SWindow).ClientSize(FVector2D(600,600))[View];
    auto& Slate=FSlateApplication::Get(); Slate.AddWindow(Window,false);
    auto Rows=MakeShared<TArray<FRpgStoryEntry>>(); rpgwire::Act Wait;
    Wait.display=rpgwire::Act::Kind::Stay; Wait.subject="me"; AppendEvent(*Rows,Wait,TEXT("me"));
    View->Sync(Rows,{},false); View->Open(INDEX_NONE);
    auto Check=FindCheckbox(*View);
    if (TestTrue(TEXT("checkbox exists in window"),Check.IsValid()))
    {
        Slate.SetKeyboardFocus(Check);
        TestTrue(TEXT("windowed checkbox has focus before toggle"),Check->HasKeyboardFocus());
        Check->ToggleCheckedState();
        TestTrue(TEXT("the same checkbox remains in the widget tree"),FindCheckbox(*View)==Check);
        TestTrue(TEXT("checkbox retains focus after toggle"),Check->HasKeyboardFocus());
        View->Sync(MakeShared<TArray<FRpgStoryEntry>>(),{},false);
        auto Title=SpokenButton(*View,TEXT("Just happened"));
        TestTrue(TEXT("new seat returns focus to the reader button"),Title.IsValid() && Title->HasKeyboardFocus());
    }
    Slate.DestroyWindowImmediately(Window);
    return !HasAnyErrors();
}
#endif
