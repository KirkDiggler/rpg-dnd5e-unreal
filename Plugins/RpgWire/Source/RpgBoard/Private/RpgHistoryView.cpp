#include "RpgHistoryView.h"
#include "RpgLook.h"
#include "Framework/Application/SlateApplication.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SExpandableArea.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
TSharedRef<STextBlock> Words(const FString& Text, int Size, bool Accent = false)
{
    return SNew(STextBlock).Text(FText::FromString(Text)).AutoWrapText(true)
        .Font(FCoreStyle::GetDefaultFontStyle(Accent ? "Bold" : "Regular", Size));
}
}
void SRpgHistoryView::Construct(const FArguments&)
{
    ChildSlot[SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
        .BorderBackgroundColor(RpgLook::kHistoryPanel).Padding(10)
        // A compact, fixed speech width prevents expiry from narrowing the cue hit area.
        [SNew(SVerticalBox)
            + SVerticalBox::Slot().AutoHeight()[SNew(SBox).MinDesiredWidth(RpgLook::kCompactWidth)
                [SAssignNew(Body, SVerticalBox)]]
            + SVerticalBox::Slot().AutoHeight()[SAssignNew(SpeechBox,SBox).WidthOverride(RpgLook::kCompactWidth).Visibility(EVisibility::Collapsed)
                [SAssignNew(SpeechList,SVerticalBox)]]]];
    Rebuild();
}
void SRpgHistoryView::LogPreview() const
{
    for (int32 Index : DisplayedCues) UE_LOG(LogRpgPlay, Display, TEXT("EVENTS show %s"), *(*Source)[Index].Sentence);
}
TSharedRef<SWidget> SRpgHistoryView::Cue(const FRpgStoryEntry& Entry)
{
    const FString Identity = Entry.Who + TEXT("   ·   ") + Entry.Kind;
    return Words(Identity, 15);
}
void SRpgHistoryView::Sync(TSharedPtr<const TArray<FRpgStoryEntry>> NewSource, const TArray<FString>& Record, bool DebugAllowed, const TSet<FString>& Offers)
{
    ReplyMembers = Offers;
    const bool Reset = NewSource != Source || (NewSource && NewSource->Num() < Count);
    const bool RestoreFocus = Reset && HasFocusedDescendants();
    const int32 Previous = Count;
    const bool ConfigChanged = bDebugAllowed != DebugAllowed;
    const bool RecordsChanged = bDebug && DebugLines != Record;
    Source = MoveTemp(NewSource); Count = Source ? Source->Num() : 0;
    bDebugAllowed = DebugAllowed;
    if (DebugAllowed) DebugLines = Record; else { DebugLines.Reset(); bDebug = false; }
    if (Reset) { Selected = INDEX_NONE; bOpen = bDebug = bShowAll = false; }
    if (Reset || bOpen) ClearSpeech();
    else for (int32 I = Previous; I < Count; ++I)
        if ((*Source)[I].bSpeech && !(*Source)[I].bCatchUp && !(*Source)[I].bRoutine) AppendSpeech(I);
    RefreshReply();
    if (Reset) Recent.Reset();
    bool CuesChanged = false;
    for (int32 I = Reset ? 0 : Previous; I < Count; ++I) if ((*Source)[I].bCue && !(*Source)[I].bRoutine)
    {
        Recent.Insert(I, 0); if (Recent.Num() > 3) Recent.Pop();
        CuesChanged = true;
    }
    if (Reset || ConfigChanged || RecordsChanged || (!bOpen && CuesChanged))
    {
        // Reordering cues also moves the speech below them. Keep both targets
        // still until the pointer leaves, but release new speech immediately.
        if (!Reset && !bOpen && ProtectsCompactLayout()) bRebuildPending = true;
        else Rebuild();
    }
    else if (bOpen && !bDebug) for (int32 I = Previous; I < Count; ++I) AddEntry(I);
    if (RestoreFocus && Toggle) FSlateApplication::Get().SetKeyboardFocus(Toggle);
}
void SRpgHistoryView::RefreshReply()
{
    for (const auto& Row : SpeechRows)
        Row->Reply->SetVisibility(Source && Source->IsValidIndex(Row->Index) &&
            !(*Source)[Row->Index].ReplyMember.IsEmpty() && ReplyMembers.Contains((*Source)[Row->Index].ReplyMember)
            ? EVisibility::Visible : (Source && Source->IsValidIndex(Row->Index) && !(*Source)[Row->Index].ReplyMember.IsEmpty()
                ? EVisibility::Hidden : EVisibility::Collapsed));
}
void SRpgHistoryView::ClearSpeech()
{
    SpeechRows.Reset();
    SpeechList->ClearChildren();
    SpeechBox->SetVisibility(EVisibility::Collapsed);
}
void SRpgHistoryView::AppendSpeech(int32 Index)
{
    const auto Row = MakeShared<FSpeechRow>();
    Row->Index = Index;
    const FString Member = (*Source)[Index].ReplyMember;
    const TWeakPtr<const TArray<FRpgStoryEntry>> AtBuild = Source;
    const TWeakPtr<FSpeechRow> WeakRow = Row;
    auto Current = [this,WeakRow,AtBuild] {
        auto Pinned = WeakRow.Pin();
        return Pinned && AtBuild.Pin() == Source && SpeechRows.Contains(Pinned);
    };
    auto Hover = [WeakRow,Current]{ if (Current()) WeakRow.Pin()->bHovered = true; };
    auto Leave = [WeakRow,Current]{ if (Current()) WeakRow.Pin()->bHovered = false; };
    Row->Widget = SNew(SVerticalBox)
        + SVerticalBox::Slot().AutoHeight()[SNew(SButton).ContentPadding(8).HAlign(HAlign_Left)
        .OnHovered_Lambda(Hover).OnUnhovered_Lambda(Leave)
        .OnClicked_Lambda([this,Index,Current]{ if (Current()) Open(Index); return FReply::Handled(); })
        [SNew(SBox).WidthOverride(RpgLook::kCueWidth)[Words((*Source)[Index].Sentence,17)]]]
        + SVerticalBox::Slot().AutoHeight()[SAssignNew(Row->Reply,SButton).HAlign(HAlign_Left)
        .OnHovered_Lambda(Hover).OnUnhovered_Lambda(Leave)
        .OnClicked_Lambda([this,Current,Member]{ if (Current() && !Member.IsEmpty() && ReplyMembers.Contains(Member) && OnReply) OnReply(Member); return FReply::Handled(); })
        [Words(TEXT("Reply"),16)]];
    SpeechRows.Add(Row);
    SpeechList->AddSlot().AutoHeight()[Row->Widget.ToSharedRef()];
    SpeechBox->SetVisibility(EVisibility::Visible);
    PruneSpeech();
    // This records widget release, not a paint or proof that pixels were seen.
    UE_LOG(LogRpgPlay, Display, TEXT("EVENTS speech widget released index=%d %s"), Index, *(*Source)[Index].Sentence);
}
void SRpgHistoryView::PruneSpeech()
{
    // Never remove a row above a hovered target: even a different row's
    // expiry would move that target under a stationary pointer. One extra
    // row is permitted while hovering the last row of a full preview.
    constexpr int32 Limit = 3;
    int32 Hovered = SpeechRows.IndexOfByPredicate([](const auto& Row){ return Row->bHovered; });
    for (int32 I = SpeechRows.Num() - 1; I >= 0; --I)
        if (I != Hovered && (Hovered == INDEX_NONE || I > Hovered) && SpeechRows[I]->ReadTimeLeft <= 0.f)
        {
            SpeechList->RemoveSlot(SpeechRows[I]->Widget.ToSharedRef());
            SpeechRows.RemoveAt(I);
        }
    while (SpeechRows.Num() > Limit)
    {
        Hovered = SpeechRows.IndexOfByPredicate([](const auto& Row){ return Row->bHovered; });
        const int32 Victim = Hovered == INDEX_NONE ? 0 : Hovered + 1;
        if (Victim >= SpeechRows.Num() - 1) break; // newest must remain visible
        SpeechList->RemoveSlot(SpeechRows[Victim]->Widget.ToSharedRef());
        SpeechRows.RemoveAt(Victim);
    }
    if (SpeechRows.IsEmpty()) SpeechBox->SetVisibility(EVisibility::Collapsed);
}
bool SRpgHistoryView::ProtectsCompactLayout() const
{
    return bCueHovered || SpeechRows.ContainsByPredicate([](const auto& Row){ return Row->bHovered; });
}
void SRpgHistoryView::Tick(const FGeometry& Geometry, double Now, float Delta)
{
    SCompoundWidget::Tick(Geometry,Now,Delta);
    for (const auto& Row : SpeechRows) if (!Row->bHovered) Row->ReadTimeLeft -= Delta;
    PruneSpeech();
    if (bRebuildPending && !ProtectsCompactLayout()) Rebuild();
}
void SRpgHistoryView::Open(int32 Entry)
{
    ClearSpeech();
    bOpen = true; bDebug = bShowAll = false;
    Selected = Source && Source->IsValidIndex(Entry) && !(*Source)[Entry].bRoutine ? Entry : INDEX_NONE;
    Rebuild();
    if (Close) FSlateApplication::Get().SetKeyboardFocus(Close);
}
bool SRpgHistoryView::CloseReader()
{
    if (!bOpen) return false;
    bOpen = bDebug = false; Selected = INDEX_NONE; Rebuild();
    if (Toggle) FSlateApplication::Get().SetKeyboardFocus(Toggle);
    return true;
}
FReply SRpgHistoryView::OnPreviewKeyDown(const FGeometry&, const FKeyEvent& Key)
{
    if (Key.GetKey() == EKeys::Escape && CloseReader()) return FReply::Handled();
    return FReply::Unhandled();
}
void SRpgHistoryView::Rebuild()
{
    ++CueGeneration; bCueHovered = bRebuildPending = false;
    Body->ClearChildren(); List.Reset(); Toggle.Reset(); Close.Reset(); VisibleCount = 0;
    DisplayedCues.Reset();
    if (!bOpen)
    {
        DisplayedCues = Recent;
        const uint64 Generation = CueGeneration;
        const TWeakPtr<const TArray<FRpgStoryEntry>> AtBuild = Source;
        Body->AddSlot().AutoHeight()[SAssignNew(Toggle, SButton).HAlign(HAlign_Left)
            .OnClicked_Lambda([this,Generation,AtBuild]{
                if (Generation != CueGeneration || AtBuild.Pin() != Source) return FReply::Handled();
                int32 Entry = Recent.IsEmpty() ? INDEX_NONE : Recent[0];
                if (Entry == INDEX_NONE && Source)
                    for (int32 I = Count - 1; I >= 0; --I) if (!(*Source)[I].bRoutine) { Entry = I; break; }
                Open(Entry); return FReply::Handled(); })[Words(TEXT("Just happened  ›"), 17, true)]];
        for (int32 I : Recent)
            Body->AddSlot().AutoHeight().Padding(0,2)[SNew(SButton).ContentPadding(0)
                .OnHovered_Lambda([this,Generation]{ if (Generation == CueGeneration) bCueHovered = true; })
                .OnUnhovered_Lambda([this,Generation]{ if (Generation == CueGeneration) bCueHovered = false; })
                .OnClicked_Lambda([this,I,Generation,AtBuild]{
                    if (Generation == CueGeneration && AtBuild.Pin() == Source && Source && Source->IsValidIndex(I)) Open(I);
                    return FReply::Handled(); })[Cue((*Source)[I])]];
        return;
    }
    auto Header = SNew(SHorizontalBox);
    Body->AddSlot().AutoHeight().Padding(0,0,0,6)[Header];
    Header->AddSlot().FillWidth(1).VAlign(VAlign_Center)[Words(bDebug ? TEXT("Developer record") : TEXT("What happened"), 18, true)];
    if (bDebugAllowed) Header->AddSlot().AutoWidth()[SNew(SButton).Text(FText::FromString(bDebug ? TEXT("History") : TEXT("Debug")))
        .OnClicked_Lambda([this]{ bDebug = !bDebug; Rebuild(); return FReply::Handled(); })];
    Header->AddSlot().AutoWidth()[SAssignNew(Close,SButton).Text(FText::FromString(TEXT("Close"))).OnClicked_Lambda([this]{ CloseReader(); return FReply::Handled(); })];
    if (!bDebug) Body->AddSlot().AutoHeight().Padding(0,0,0,6)
        [SNew(SCheckBox).IsChecked_Lambda([this]{ return bShowAll ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
            .OnCheckStateChanged_Lambda([this](ECheckBoxState State){ bShowAll = State == ECheckBoxState::Checked; RenderEntries(); })
            [Words(TEXT("Show all events"), 14)]];
    Body->AddSlot().AutoHeight()[SNew(SBox).WidthOverride(RpgLook::kReaderWidth).MaxDesiredHeight(RpgLook::kReaderHeight)[SAssignNew(List,SScrollBox)]];
    if (bDebug) { for (const auto& Line : DebugLines) List->AddSlot()[Words(Line,12)]; }
    else RenderEntries();
}
void SRpgHistoryView::RenderEntries()
{
    List->ClearChildren(); VisibleCount = 0;
    for (int32 I = 0; I < Count; ++I) AddEntry(I);
    if (!VisibleCount) List->AddSlot()[Words(Count ? TEXT("No events to show.") : TEXT("No story yet."), 13)];
}
void SRpgHistoryView::AddEntry(int32 Index)
{
    const auto& Entry = (*Source)[Index];
    if (Entry.bRoutine && !bShowAll) return;
    if (!VisibleCount) List->ClearChildren();
    ++VisibleCount;
    auto Card = SNew(SVerticalBox);
    const bool Nested = Index > 0 && !Entry.Group.IsEmpty() && (*Source)[Index-1].Group == Entry.Group;
    List->AddSlot().Padding(Nested ? 18.f : 2.f,5.f,4.f,5.f)[Card];
    Card->AddSlot().AutoHeight()[Words((Index == Selected ? TEXT("›  ") : TEXT("")) + Entry.Who + TEXT("   ·   ") + Entry.Kind, 15, true)];
    Card->AddSlot().AutoHeight()[Words(Entry.Sentence, 17)];
    if (!Entry.OtherRoll.IsEmpty()) Card->AddSlot().AutoHeight()[Words(Entry.OtherRoll, 15)];
    if (Entry.Check)
    {
        const auto& Roll = Entry.Check.GetValue();
        Card->AddSlot().AutoHeight()[Words(Roll.Summary(Entry.bAttackCheck), 16)];
        TArray<FString> Details, Faces;
        if (!Roll.Expression.IsEmpty()) Details.Add(Roll.Expression);
        for (auto Face : Roll.Faces) Faces.Add(FString::FromInt(Face));
        if (Faces.Num()) Details.Add(TEXT("Kept faces: ") + FString::Join(Faces, TEXT(", ")));
        for (const auto& Mod : Roll.Modifiers) Details.Add(FString::Printf(TEXT("%s %+d"), *Mod.Key, Mod.Value));
        if (!Details.IsEmpty()) Card->AddSlot().AutoHeight()[SNew(SExpandableArea).InitiallyCollapsed(true)
            .HeaderContent()[Words(TEXT("Breakdown"),14)].BodyContent()[Words(FString::Join(Details,TEXT("   ·   ")),15)]];
    }
    if (Index == Selected) List->ScrollDescendantIntoView(Card, false, EDescendantScrollDestination::Center);
}
