#include "RpgHistoryView.h"
#include "Blueprint/UserWidget.h"
#include "RpgLook.h"
#include "Components/TextBlock.h"
#include "GameFramework/PlayerController.h"
#include "Framework/Application/SlateApplication.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/PackageName.h"
#include "Styling/CoreStyle.h"
#include "UObject/UnrealType.h"
#include "Widgets/Input/SButton.h"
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
        .Font(FCoreStyle::GetDefaultFontStyle(Accent ? "Bold" : "Regular", Size))
        .ColorAndOpacity(Accent ? RpgLook::kHistoryGold : FLinearColor::White);
}
}
void SRpgHistoryView::Construct(const FArguments&, APlayerController* Player)
{
    Owner = Player;
    FString Path;
    if (Player && GConfig->GetString(TEXT("Rpg.History"), TEXT("RecentRowClass"), Path, GGameIni) &&
        FPackageName::DoesPackageExist(FPackageName::ObjectPathToPackageName(Path)))
        CueClass.Reset(LoadClass<UUserWidget>(nullptr, *Path));
    ChildSlot[SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
        .BorderBackgroundColor(RpgLook::kHistoryPanel).Padding(10)
        [SNew(SVerticalBox)
            + SVerticalBox::Slot().AutoHeight()[SAssignNew(SpeechBox,SBox).Visibility(EVisibility::Collapsed)]
            + SVerticalBox::Slot().AutoHeight()[SAssignNew(Body, SVerticalBox)]]];
    Rebuild();
}
void SRpgHistoryView::LogPreview() const
{
    if (!bOpen) for (int32 Index : Recent) UE_LOG(LogRpgPlay, Display, TEXT("EVENTS show %s"), *(*Source)[Index].Sentence);
}
TSharedRef<SWidget> SRpgHistoryView::Cue(const FRpgStoryEntry& Entry)
{
    const FString Identity = Entry.Who + TEXT("   ·   ") + Entry.Kind;
    if (auto* Class = CueClass.Get(); Class && Owner.IsValid())
        if (auto* Row = CreateWidget<UUserWidget>(Owner.Get(), Class))
        {
            auto* Demo = FindFProperty<FBoolProperty>(Class, TEXT("bDemoActive"));
            auto* Label = Cast<UTextBlock>(Row->GetWidgetFromName(TEXT("TXT_Event")));
            if (Demo && Label)
            {
                Demo->SetPropertyValue_InContainer(Row, false);
                const FText Text = FText::FromString(Identity);
                if (auto* Override = FindFProperty<FTextProperty>(Class, TEXT("Text_Override")))
                    Override->SetPropertyValue_InContainer(Row, Text);
                auto Widget = Row->TakeWidget(); // constructs the Blueprint before overriding its sample text
                Label->SetText(Text);
                auto Font = Label->GetFont(); Font.Size = 19; Label->SetFont(Font);
                Row->SetVisibility(ESlateVisibility::HitTestInvisible);
                return SNew(SBox).WidthOverride(RpgLook::kCueWidth).HeightOverride(RpgLook::kCueHeight)[Widget];
            }
        }
    return Words(Identity, 13);
}
void SRpgHistoryView::Sync(TSharedPtr<const TArray<FRpgStoryEntry>> NewSource, const TArray<FString>& Record, bool DebugAllowed, const TSet<FString>& Offers)
{
    ReplyMembers = Offers;
    const bool Reset = NewSource != Source;
    const int32 Previous = Count;
    const bool ConfigChanged = bDebugAllowed != DebugAllowed;
    const bool RecordsChanged = bDebug && DebugLines != Record;
    Source = MoveTemp(NewSource); Count = Source ? Source->Num() : 0;
    bDebugAllowed = DebugAllowed;
    if (DebugAllowed) DebugLines = Record; else { DebugLines.Reset(); bDebug = false; }
    if (Reset) { Selected = INDEX_NONE; bOpen = bDebug = false; }
    if (Reset || bOpen) { ClearSpeech(); NextSpeech = Count; }
    else if (SpeechIndex == INDEX_NONE) AdvanceSpeech();
    RefreshReply();
    if (Reset) Recent.Reset();
    bool CuesChanged = false;
    for (int32 I = Reset ? 0 : Previous; I < Count; ++I) if ((*Source)[I].bCue)
    {
        Recent.Insert(I, 0); if (Recent.Num() > 3) Recent.Pop();
        CuesChanged = true;
    }
    if (Reset || ConfigChanged || RecordsChanged || (!bOpen && CuesChanged)) Rebuild();
    else if (bOpen && !bDebug) for (int32 I = Previous; I < Count; ++I) AddEntry(I);
}
void SRpgHistoryView::RefreshReply()
{
    if (ReplyButton && Source && Source->IsValidIndex(SpeechIndex))
        ReplyButton->SetVisibility(ReplyMembers.Contains((*Source)[SpeechIndex].ReplyMember) ? EVisibility::Visible : EVisibility::Collapsed);
}
void SRpgHistoryView::ClearSpeech()
{
    ReplyButton.Reset();
    SpeechIndex = INDEX_NONE; bReadingSpeech = false;
    SpeechBox->SetVisibility(EVisibility::Collapsed);
    SpeechBox->SetContent(SNullWidget::NullWidget);
}
void SRpgHistoryView::AdvanceSpeech()
{
    while (NextSpeech < Count && (!(*Source)[NextSpeech].bSpeech || (*Source)[NextSpeech].bCatchUp)) ++NextSpeech;
    if (NextSpeech == Count) { if (SpeechIndex != INDEX_NONE) ClearSpeech(); return; }
    const int32 Index = NextSpeech++;
    SpeechIndex = Index; bReadingSpeech = false; ReadTimeLeft = 8.f;
    const FString Member = (*Source)[Index].ReplyMember;
    const TWeakPtr<const TArray<FRpgStoryEntry>> AtBuild = Source;
    auto Current = [this,Index,AtBuild]{ return SpeechIndex == Index && AtBuild.Pin() == Source; };
    auto Hover = [this,Current]{ if (Current()) bReadingSpeech = true; };
    auto Leave = [this,Current]{ if (Current()) bReadingSpeech = false; };
    auto CanReply = [this,Current,Member]{ return Current() && !Member.IsEmpty() && ReplyMembers.Contains(Member); };
    SpeechBox->SetContent(SNew(SVerticalBox)
        + SVerticalBox::Slot().AutoHeight()[SNew(SButton).ContentPadding(8).HAlign(HAlign_Left)
        .OnHovered_Lambda(Hover).OnUnhovered_Lambda(Leave)
        .OnClicked_Lambda([this,Index,Current]{ if (Current()) Open(Index); return FReply::Handled(); })
        [SNew(SBox).WidthOverride(RpgLook::kCueWidth)[Words((*Source)[Index].Sentence,17)]]]
        + SVerticalBox::Slot().AutoHeight()[SAssignNew(ReplyButton,SButton).HAlign(HAlign_Left)
        .OnHovered_Lambda(Hover).OnUnhovered_Lambda(Leave)
        .OnClicked_Lambda([this,CanReply,Member]{ if (CanReply() && OnReply) OnReply(Member); return FReply::Handled(); })
        [Words(TEXT("Reply"),16)]]);
    RefreshReply();
    SpeechBox->SetVisibility(EVisibility::Visible);
}
void SRpgHistoryView::Tick(const FGeometry& Geometry, double Now, float Delta)
{
    SCompoundWidget::Tick(Geometry,Now,Delta);
    if (SpeechIndex != INDEX_NONE && !bReadingSpeech && (ReadTimeLeft -= Delta) <= 0.f) AdvanceSpeech();
}
void SRpgHistoryView::Open(int32 Entry)
{
    ClearSpeech(); NextSpeech = Count;
    bOpen = true; bDebug = false; Selected = Source && Source->IsValidIndex(Entry) ? Entry : INDEX_NONE;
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
    Body->ClearChildren(); List.Reset(); Toggle.Reset(); Close.Reset();
    if (!bOpen)
    {
        Body->AddSlot().AutoHeight()[SAssignNew(Toggle, SButton).HAlign(HAlign_Left)
            .OnClicked_Lambda([this]{ Open(Recent.IsEmpty() ? Count-1 : Recent[0]); return FReply::Handled(); })[Words(TEXT("Just happened  ›"), 17, true)]];
        for (int32 I : Recent)
            Body->AddSlot().AutoHeight().Padding(0,2)[SNew(SButton).ContentPadding(0)
                .OnClicked_Lambda([this,I]{ Open(I); return FReply::Handled(); })[Cue((*Source)[I])]];
        return;
    }
    auto Header = SNew(SHorizontalBox);
    Body->AddSlot().AutoHeight().Padding(0,0,0,6)[Header];
    Header->AddSlot().FillWidth(1).VAlign(VAlign_Center)[Words(bDebug ? TEXT("Developer record") : TEXT("What happened"), 18, true)];
    if (bDebugAllowed) Header->AddSlot().AutoWidth()[SNew(SButton).Text(FText::FromString(bDebug ? TEXT("History") : TEXT("Debug")))
        .OnClicked_Lambda([this]{ bDebug = !bDebug; Rebuild(); return FReply::Handled(); })];
    Header->AddSlot().AutoWidth()[SAssignNew(Close,SButton).Text(FText::FromString(TEXT("Close"))).OnClicked_Lambda([this]{ CloseReader(); return FReply::Handled(); })];
    Body->AddSlot().AutoHeight()[SNew(SBox).WidthOverride(RpgLook::kReaderWidth).MaxDesiredHeight(RpgLook::kReaderHeight)[SAssignNew(List,SScrollBox)]];
    if (bDebug) { for (const auto& Line : DebugLines) List->AddSlot()[Words(Line,12)]; }
    else for (int32 I = 0; I < Count; ++I) AddEntry(I);
    if (!Count && !bDebug) List->AddSlot()[Words(TEXT("No story yet."), 13)];
}
void SRpgHistoryView::AddEntry(int32 Index)
{
    const auto& Entry = (*Source)[Index];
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
