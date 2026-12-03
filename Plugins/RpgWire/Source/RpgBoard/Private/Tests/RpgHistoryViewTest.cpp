#if WITH_DEV_AUTOMATION_TESTS
#include "RpgHistoryView.h"
#include "RpgDescribe.h"
#include "RpgSession.h"
#include "Input/Events.h"
#include "Layout/ArrangedChildren.h"
#include "Misc/AutomationTest.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SScrollBox.h"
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
#endif
