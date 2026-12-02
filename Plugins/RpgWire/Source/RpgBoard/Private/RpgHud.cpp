#include "RpgHud.h"

#include "Brushes/SlateColorBrush.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/IConsoleManager.h"
#include "RpgLook.h"
#include "RpgLobbyModel.h"
#include "RpgHistoryView.h"
#include "RpgPlay.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SComboBox.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SNumericEntryBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/SWindow.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
#if !UE_BUILD_SHIPPING
    TAutoConsoleVariable<int32> InspectorPage(TEXT("rpg.play.inspector"), 0,
        TEXT("Playback inspector: 0 off, 1 latest, 2 and up older pages"));
    TAutoConsoleVariable<int32> RecordHud(TEXT("rpg.hud.record"), 0, TEXT("Show the last eight record beats or refusals"));
#endif
    bool ShowRecord()
    {
#if !UE_BUILD_SHIPPING
        return RecordHud.GetValueOnGameThread() != 0;
#else
        return false;
#endif
    }

    FBox2D PanelArea(const SWidget& Widget)
    {
        const auto& Geometry = Widget.GetCachedGeometry();
        const FVector2D Min = Geometry.LocalToAbsolute(FVector2D::ZeroVector);
        const FVector2D Max = Geometry.LocalToAbsolute(Geometry.GetLocalSize());
        return Max.X > Min.X && Max.Y > Min.Y ? FBox2D(Min, Max) : FBox2D(ForceInit);
    }

    const FSlateColorBrush PanelBrush(FLinearColor(0.025f, 0.03f, 0.04f, 0.95f));
    const FButtonStyle& VerbStyle()
    {
        static const FButtonStyle Style = []
        {
            const FSlateColorBrush Enabled(FLinearColor::FromSRGBColor(FColor(0x25, 0x74, 0xAD)));
            const FSlateColorBrush Disabled(FLinearColor(0.10f, 0.10f, 0.10f));
            return FButtonStyle().SetNormal(Enabled).SetHovered(Enabled).SetPressed(Enabled).SetDisabled(Disabled);
        }();
        return Style;
    }
}

void ARpgHud::SetStatus(const FString& Line) { Status = Line; }
void ARpgHud::SetPlay(URpgPlay* InPlay)
{
    if (Play.Get() != InPlay) { DrawnRoll = 0; RollProgress = 0.f; }
    Play = InPlay;
}

void ARpgHud::SetPanel(const FRpgPanelModel& Model)
{
    Presentation = Model.Presentation;
    Panel = MakeShared<FRpgPanelModel>(Model);
    if (!GEngine || !GEngine->GameViewport || !FApp::CanEverRender())
    {
        if (Play.IsValid() && Model.Roll.Phase == ERpgRollPhase::Rolling) Play->FinishRoll(Model.Roll.Ticket);
        return;
    }
    const bool bAttach = !Root;
    ClearLobby();
    RebuildWidgets(Model);
    if (bAttach) GEngine->GameViewport->AddViewportWidgetContent(Root.ToSharedRef(), 10);
}

bool ARpgHud::CloseHistory() { return HistoryView && HistoryView->CloseReader(); }

void ARpgHud::ShowRestart(const FRpgPanelModel& Model)
{
    if (Model.Restart == RestartStage && Model.RestartError == RestartMessage) return;
    RestartStage = Model.Restart; RestartMessage = Model.RestartError;
    if (!RestartBox) Root->AddSlot().HAlign(HAlign_Right).VAlign(VAlign_Top).Padding(18)
        [SAssignNew(RestartBox,SVerticalBox)];
    RestartBox->ClearChildren();
    auto Line = [this](const FString& Text) { RestartBox->AddSlot().AutoHeight()[SNew(STextBlock).WrapTextAt(330).Text(FText::FromString(Text))]; };
    auto Button = [this](const TCHAR* Text,void(URpgPlay::*Fn)()) {
        RestartBox->AddSlot().AutoHeight()[SNew(SButton).Text(FText::FromString(Text))
            .OnClicked_Lambda([Weak=Play,Fn]{ if (auto* P=Weak.Get()) (P->*Fn)(); return FReply::Handled(); })];
    };
    if (!RestartMessage.IsEmpty()) Line(RestartMessage);
    switch (RestartStage)
    {
    case ERpgRestart::Offered: Button(TEXT("Restart run…"),&URpgPlay::AskRestart); break;
    case ERpgRestart::Confirm:
        Line(TEXT("Abandon this solo run and start the same dungeon again with this character?"));
        Button(TEXT("Keep playing"),&URpgPlay::CancelRestart);
        Button(TEXT("Abandon and restart"),&URpgPlay::ConfirmRestart); break;
    case ERpgRestart::Working: Line(TEXT("Restarting…")); break;
    case ERpgRestart::Retry: Button(TEXT("Continue restart"),&URpgPlay::ConfirmRestart); break;
    default: break;
    }
}

void ARpgHud::MarkTargetRow(FString Member, bool Keyboard, bool Entering)
{
    FString& Current = Keyboard ? KeySpeaker : HoverSpeaker;
    if (!Entering && Current != Member) return;
    Current = Entering ? Member : FString();
    if (Play.IsValid()) Play->FocusTarget(Entering ? Member : (Keyboard ? HoverSpeaker : KeySpeaker));
}

void ARpgHud::RebuildWidgets(const FRpgPanelModel& Model)
{
    Presentation = Model.Presentation;
    if (!Root) Root = SNew(SOverlay).Visibility(EVisibility::SelfHitTestInvisible);
    if (!Rows)
    {
        Root->AddSlot().HAlign(HAlign_Fill).VAlign(VAlign_Bottom).Padding(12.f)
            [SNew(SBorder).BorderImage(&PanelBrush).Padding(10.f)[SAssignNew(Rows, SVerticalBox)]];
#if !UE_BUILD_SHIPPING
        Root->AddSlot().HAlign(HAlign_Right).VAlign(VAlign_Top).Padding(12.f,76.f,12.f,0.f)
        [SNew(SBorder).BorderImage(&PanelBrush).Padding(8.f)
            .Visibility_Lambda([] { return InspectorPage.GetValueOnGameThread() > 0 ? EVisibility::HitTestInvisible : EVisibility::Collapsed; })
            [SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Regular", 15)).Text_Lambda([Weak=TWeakObjectPtr<ARpgHud>(this)] {
                const auto* Hud = Weak.Get();
                if (!Hud || !Hud->Play.IsValid() || InspectorPage.GetValueOnGameThread() <= 0) return FText::GetEmpty();
                const auto Lines = Hud->Play->DescribePlaybackTrace();
                if (Lines.IsEmpty()) return FText::FromString(TEXT("Playback inspector\nWaiting for a floor reveal or an attack."));
                constexpr int32 PageSize = 8;
                const int32 Pages = FMath::DivideAndRoundUp(Lines.Num(),PageSize);
                const int32 Page = FMath::Clamp(InspectorPage.GetValueOnGameThread(),1,Pages);
                const int32 End = Lines.Num() - (Page-1)*PageSize;
                FString Text = FString::Printf(TEXT("Playback inspector   ·   %d/%d  (1 = latest)"),Page,Pages);
                for (int32 I=FMath::Max(0,End-PageSize); I<End; ++I) Text += TEXT("\n") + Lines[I];
                return FText::FromString(Text);
            })]];
#endif
    }
    const float Scale = FMath::Max(RpgLook::kHudMinScale, FSlateApplication::Get().GetApplicationScale());
    FSlateFontInfo Font = FCoreStyle::Get().GetWidgetStyle<FTextBlockStyle>("NormalText").Font;
    Font.Size *= Scale;
    FVector2D Size(0,0);
    if (GEngine && GEngine->GameViewport) GEngine->GameViewport->GetViewportSize(Size);
    const float TargetScale = FMath::Clamp(float(FMath::Min(Size.X,Size.Y))/RpgLook::kTargetReferenceHeight,1.f,RpgLook::kTargetMaxScale);
    auto TargetFont = Font; TargetFont.Size = FMath::RoundToInt(RpgLook::kTargetFont * TargetScale);
    if (!PreviewBox)
        Root->AddSlot().HAlign(HAlign_Right).VAlign(VAlign_Center).Padding(12.f)
        [SAssignNew(PreviewBox,SBox)[SNew(SBorder).BorderImage(&PanelBrush).Padding(12.f)
            [SNew(SScrollBox) + SScrollBox::Slot()[SAssignNew(PreviewText,STextBlock).AutoWrapText(true)]]]];
    PreviewBox->SetWidthOverride(RpgLook::kPreviewWidth * TargetScale);
    PreviewBox->SetMaxDesiredHeight(RpgLook::kPreviewHeight * TargetScale);
    PreviewBox->SetVisibility(Model.FocusedInfo ? EVisibility::Visible : EVisibility::Collapsed);
    PreviewText->SetFont(TargetFont); PreviewText->SetText(FText::FromString(Model.CompactText()));
    if (!DetailsBox)
        Root->AddSlot().HAlign(HAlign_Left).VAlign(VAlign_Center).Padding(12.f)
        [SAssignNew(DetailsBox,SBox)[SNew(SBorder).BorderImage(&PanelBrush).Padding(12.f)
            [SNew(SVerticalBox)
                + SVerticalBox::Slot().AutoHeight()[SNew(SButton).Text(FText::FromString(TEXT("Pinned details   ·   Close (Esc)")))
                    .OnClicked_Lambda([Weak=Play] { if (auto* P=Weak.Get()) P->CloseInspection(); return FReply::Handled(); })]
                + SVerticalBox::Slot().FillHeight(1.f)[SNew(SScrollBox) + SScrollBox::Slot()[SAssignNew(DetailsText,STextBlock).AutoWrapText(true)]]]]];
    DetailsBox->SetWidthOverride(RpgLook::kPreviewWidth * TargetScale);
    DetailsBox->SetHeightOverride(RpgLook::kPreviewHeight * TargetScale);
    DetailsBox->SetVisibility(Model.bHasPin ? EVisibility::Visible : EVisibility::Collapsed);
    DetailsText->SetFont(TargetFont); DetailsText->SetText(FText::FromString(Model.DetailsText()));
    UE_LOG(LogRpgPlay, Display, TEXT("PANEL scale=%.2f"), Scale);
    if (!HistoryView) Root->AddSlot().HAlign(HAlign_Left).VAlign(VAlign_Top).Padding(18,70,18,0)
        [SAssignNew(HistoryView, SRpgHistoryView)];
    if (!ScreenOverlay)
        Root->AddSlot().HAlign(HAlign_Fill).VAlign(VAlign_Fill)
        [SAssignNew(ScreenOverlay,SBorder)
            .Visibility(EVisibility::Collapsed)
            .BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
            .Padding(80.f)
            [SNew(SBox).HAlign(HAlign_Center).VAlign(VAlign_Center)
                [SAssignNew(ScreenWords,STextBlock)
                    .Font(FCoreStyle::GetDefaultFontStyle("Bold", RpgLook::kShowWordsFont))
                    .Justification(ETextJustify::Center)
                    .ColorAndOpacity(FLinearColor::White)
                    .AutoWrapText(true)]]];
    ScreenOverlay->SetVisibility(Presentation.Fade > 0.f || Presentation.bWords ? EVisibility::HitTestInvisible : EVisibility::Collapsed);
    ScreenOverlay->SetBorderBackgroundColor(FLinearColor(0.f,0.f,0.f,Presentation.Fade));
    ScreenWords->SetText(Presentation.bWords ? FText::FromString(Presentation.Words) : FText::GetEmpty());
    bRecordVisible = ShowRecord();
    HistoryView->OnReply = [Weak=Play](const FString& Member){ if (auto* P=Weak.Get()) P->OpenReply(Member); };
    HistoryView->Sync(Model.History, Model.Record, bRecordVisible, Model.ReplyMembers);
    ShowRestart(Model);
    VisibleEvents = HistoryView->PreviewCount();
    bNeedsRects = true;
    TArray<FString> Members;
    Model.Standing.GetKeys(Members);
    Members.Sort();
    for (FString& Member : Members) Member += Model.Standing.FindRef(Member) == 2 ? TEXT(": downed") : TEXT(": up");
    const FString Standing = FString::Join(Members, TEXT(" · "));
    if (Bar && CachedVerbs == Model.Verbs && CachedChoices == Model.Choices && CachedStatus == Status && CachedStanding == Standing &&
        CachedTargetRows == Model.TargetRows && CachedSpeaker == Model.SelectedSpeaker && CachedSelector == Model.TargetSelector && CachedScale == TargetScale) return;
    CachedScale = TargetScale; CachedSelector = Model.TargetSelector;
    CachedTargetRows = Model.TargetRows; CachedSpeaker = Model.SelectedSpeaker;
    CachedVerbs = Model.Verbs; CachedChoices = Model.Choices; CachedStatus = Status; CachedStanding = Standing;
    Rows->ClearChildren(); Buttons.Reset();
    HoverSpeaker.Reset(); KeySpeaker.Reset();
    if (Model.SelectedSpeaker.IsEmpty() && !Model.TargetRows.IsEmpty())
    {
        TSharedPtr<SScrollBox> Targets;
        Rows->AddSlot().AutoHeight().HAlign(HAlign_Center)[SNew(SBox).WidthOverride(RpgLook::kCueWidth * TargetScale).MaxDesiredHeight(RpgLook::kSpeechMenuHeight * TargetScale)[SAssignNew(Targets,SScrollBox)]];
        for (const auto& Row : Model.TargetRows)
        {
            const FString Id = Row.Member;
            const auto Button = SNew(SButton).ContentPadding(FMargin(RpgLook::kHudButtonPaddingX,RpgLook::kHudButtonPaddingY))
                .OnHovered_UObject(this,&ARpgHud::MarkTargetRow,Id,false,true)
                .OnUnhovered_UObject(this,&ARpgHud::MarkTargetRow,Id,false,false)
                .OnClicked_Lambda([Weak=Play,Id,Selector=Model.TargetSelector]{ if (auto* P=Weak.Get()) P->SelectTarget(Id,Selector); return FReply::Handled(); })
                [SNew(STextBlock).Font(TargetFont).AutoWrapText(true).Text(FText::FromString(Row.bAvailable ? Row.Label : Row.Label + TEXT(" · unavailable")))];
            Button->SetOnFocusReceived(FSimpleDelegate::CreateUObject(this,&ARpgHud::MarkTargetRow,Id,true,true));
            Button->SetOnFocusLost(FSimpleDelegate::CreateUObject(this,&ARpgHud::MarkTargetRow,Id,true,false));
            if (Model.TargetSelector.IsEmpty()) Targets->AddSlot()[Button];
            else Targets->AddSlot()[SNew(SHorizontalBox)
                + SHorizontalBox::Slot().FillWidth(1.f)[Button]
                + SHorizontalBox::Slot().AutoWidth()[SNew(SButton)
                    .ToolTipText(FText::FromString(TEXT("Pin details without attacking (I)")))
                    .OnClicked_Lambda([Weak=Play,Id,Selector=Model.TargetSelector]{ if (auto* P=Weak.Get()) { P->PinTarget(Selector,Id); } return FReply::Handled(); })
                    [SNew(STextBlock).Font(TargetFont).Text(FText::FromString(TEXT("Pin")))]]];
            Buttons.Emplace((Model.TargetSelector.IsEmpty() ? FString(TEXT("Say target ")) : FString(TEXT("Attack target "))) + Id, Button);
        }
    }
    for (const auto& Choice : Model.Choices)
        Rows->AddSlot().AutoHeight()[SNew(SButton).IsEnabled(Choice.bEnabled).ContentPadding(FMargin(RpgLook::kHudButtonPaddingX,RpgLook::kHudButtonPaddingY))
            .OnClicked_Lambda([Weak=Play, Choice]{ if (auto* Target = Weak.Get()) Target->ChooseLine(Choice); return FReply::Handled(); })
            [SNew(STextBlock).Font(TargetFont).AutoWrapText(true).Text(FText::FromString(Choice.bEnabled ? Choice.Label : Choice.Label + TEXT(" · waiting on a roll")))]];
    Rows->AddSlot().AutoHeight()[SAssignNew(Bar, SHorizontalBox)];
    Bar->AddSlot().FillWidth(1.f).VAlign(VAlign_Center).Padding(0.f, 0.f, 8.f, 0.f)
    [
        SNew(SVerticalBox)
        + SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).Font(Font).Text(FText::FromString(Status)).AutoWrapText(true)]
        + SVerticalBox::Slot().AutoHeight()
        [SNew(SBox).MaxDesiredHeight(72.f)
            [SNew(SScrollBox) + SScrollBox::Slot()
                [SNew(STextBlock).Font(Font).Text(FText::FromString(FString::Join(Members, TEXT(" · ")))).AutoWrapText(true)]]]
    ];
    const auto Centre = SNew(SHorizontalBox);
    Bar->AddSlot().FillWidth(1.f).HAlign(HAlign_Center).VAlign(VAlign_Center)[Centre];
    for (const auto& Verb : Model.Verbs)
    {
        const auto Button = SNew(SButton).ButtonStyle(&VerbStyle()).IsEnabled(Verb.bEnabled).IsFocusable(false)
            .ToolTipText(FText::FromString(Verb.Reason)).ContentPadding(FMargin(RpgLook::kHudButtonPaddingX * Scale, RpgLook::kHudButtonPaddingY * Scale))
            .OnClicked_Lambda([Weak = Play, Id = Verb.Verb, Selector = Verb.Selector]
            {
                if (auto* Target = Weak.Get()) Target->PressVerb(Id,Selector);
                return FReply::Handled();
            })
            [SNew(STextBlock).Font(Font).Text(FText::FromString(Verb.Label)).ColorAndOpacity(FLinearColor::White)];
        // The panel model already chooses exactly one of these two commit actions.
        if (Verb.bCommit)
            Bar->AddSlot().FillWidth(1.f).HAlign(HAlign_Right).VAlign(VAlign_Center)[Button];
        else Centre->AddSlot().AutoWidth().Padding(2.f, 0.f)[Button];
        Buttons.Emplace(Verb.Label, Button);
    }
    bNeedsRects = true;
}

bool ARpgHud::PointerIsOverPanel(const FVector2D& ScreenPos) const
{
    const auto Contains = [&ScreenPos](const SWidget& Widget)
    {
        const FBox2D Area = PanelArea(Widget);
        return Area.bIsValid && Area.IsInsideOrOn(ScreenPos);
    };
    return Root && ((DetailsBox && DetailsBox->GetVisibility().IsVisible() && Contains(*DetailsBox)) || (PreviewBox && PreviewBox->GetVisibility().IsVisible() && Contains(*PreviewBox)) || (Bar && Contains(*Bar)) || (HistoryView && Contains(*HistoryView)) || (Rows && Contains(*Rows)));
}

void ARpgHud::LogPanelRects() const
{
    if (!Root || !GEngine || !GEngine->GameViewport) return;
    const auto Window = GEngine->GameViewport->GetWindow();
    if (!Window) return;
    const FVector2D Origin = Window->GetPositionInScreen();
    const auto LogArea = [&Origin](const SWidget& Widget, bool bEvents, int32 Count)
    {
        const FBox2D Area = PanelArea(Widget);
        if (!Area.bIsValid) return;
        const FVector2D Start = Area.Min - Origin;
        const FVector2D End = Area.Max - Origin;
        if (bEvents)
        {
            UE_LOG(LogRpgPlay, Display, TEXT("PANEL events %d %d %d %d lines=%d"),
            FMath::RoundToInt32(Start.X), FMath::RoundToInt32(Start.Y), FMath::RoundToInt32(End.X), FMath::RoundToInt32(End.Y), Count);
        }
        else
        {
            UE_LOG(LogRpgPlay, Display, TEXT("PANEL bar %d %d %d %d"),
            FMath::RoundToInt32(Start.X), FMath::RoundToInt32(Start.Y), FMath::RoundToInt32(End.X), FMath::RoundToInt32(End.Y));
        }
    };
    if (LobbyScreen)
    {
        const auto Area = PanelArea(*LobbyScreen);
        if (Area.bIsValid)
        {
            const FVector2D Start = Area.Min - Origin, End = Area.Max - Origin;
            UE_LOG(LogRpgPlay, Display, TEXT("PANEL lobby %s %d %d %d %d"), *LobbyRectName,
                FMath::RoundToInt32(Start.X), FMath::RoundToInt32(Start.Y), FMath::RoundToInt32(End.X), FMath::RoundToInt32(End.Y));
        }
    }
    if (Bar) LogArea(*Bar, false, 0);
    if (HistoryView) { LogArea(*HistoryView, true, VisibleEvents); HistoryView->LogPreview(); }
    for (const auto& Entry : Buttons)
    {
        const auto& Geometry = Entry.Value->GetCachedGeometry();
        const FVector2D Position = Geometry.LocalToAbsolute(FVector2D::ZeroVector) - Origin;
        const FVector2D End = Geometry.LocalToAbsolute(Geometry.GetLocalSize()) - Origin;
        if (End.X <= Position.X || End.Y <= Position.Y) continue;
        UE_LOG(LogRpgPlay, Display, TEXT("PANEL %s %d %d %d %d enabled=%d"), *Entry.Key,
            FMath::RoundToInt32(Position.X), FMath::RoundToInt32(Position.Y), FMath::RoundToInt32(End.X), FMath::RoundToInt32(End.Y), int32(Entry.Value->IsEnabled()));
    }
}

void ARpgHud::PostRender()
{
    if ((!bShowHUD || bShowDebugInfo || !Canvas) && Panel && Panel->Roll.Phase == ERpgRollPhase::Rolling && Play.IsValid())
        Play->FinishRoll(Panel->Roll.Ticket); // no visible die to wait for
    Super::PostRender();
}

void ARpgHud::DrawRoll()
{
    if (!Canvas || !Panel || !Play.IsValid() || !GEngine) return;
    auto Card = Panel->Roll;
    if (Card.Phase != ERpgRollPhase::Rolling && Card.Phase != ERpgRollPhase::Settled) return;
    if (DrawnRoll != Card.Ticket) { DrawnRoll = Card.Ticket; RollProgress = 0.f; }
    // The settled frame draws the supplied total, never a turning die with
    // the newly released history already visible in the Slate overlay.
    if (Card.Phase == ERpgRollPhase::Rolling && RollProgress >= 1.f)
    {
        Play->FinishRoll(Card.Ticket, /*bVisibleSettle=*/true);
        Card = Panel->Roll;
    }
    const bool Rolling = Card.Phase == ERpgRollPhase::Rolling;
    const float X = FMath::Max(4.f, Canvas->ClipX - RpgLook::kRollCardWidth - 16.f), Y = 16.f;
    DrawRect(RpgLook::kHistoryPanel, X,Y,RpgLook::kRollCardWidth,48.f);
    const float A = Rolling ? (1.f-FMath::Square(1.f-RollProgress))*2.f*PI : 0.f;
    auto Corner = [&](int32 I) { return FVector2D(X+25.f,Y+24.f) + RpgLook::kRollRadius * FVector2D(FMath::Sin(A+I*PI/3.f),FMath::Cos(A+I*PI/3.f)); };
    auto Edge = [&](int32 I, int32 J) { const auto P = Corner(I), Q = Corner(J); DrawLine(P.X,P.Y,Q.X,Q.Y,RpgLook::kHistoryGold,2.f); };
    for (int I=0; I<6; ++I) { Edge(I,I+1); if (I%2 == 0) Edge(I,I+2); }
    FString Caption = TEXT("Rolling attack…");
    if (Card.Result)
    {
        const auto& Value = *Card.Result;
        Caption = FString::Printf(TEXT("d20: %d   ·   %s   ·   %s"), Value.Check.Faces[0], *Value.Check.Summary(true), *Value.Verdict);
    }
    DrawText(Caption, FLinearColor::White, X+52.f,Y+15.f,GEngine->GetMediumFont());
    if (Rolling)
    {
        RollProgress = FMath::Min(1.f,RollProgress + FMath::Min(0.1f,GetWorld()->GetDeltaSeconds()) / RpgLook::kRollAnimationSeconds);
    }
}

void ARpgHud::DrawHUD()
{
    Super::DrawHUD();
    DrawRoll();
    if (Root)
    {
        if (Panel && bRecordVisible != ShowRecord()) { const auto Previous = Panel; SetPanel(*Previous); }
        if (bNeedsRects && !Buttons.IsEmpty() && Buttons[0].Value->GetCachedGeometry().GetLocalSize().X > 0)
        {
            LogPanelRects();
            bNeedsRects = false;
        }
        return;
    }
    if (Canvas && GEngine && !Status.IsEmpty()) DrawText(Status, FLinearColor::White, 22.f, 20.f, GEngine->GetMediumFont());
}

void ARpgHud::EndPlay(const EEndPlayReason::Type Reason)
{
    if (Root && GEngine && GEngine->GameViewport) GEngine->GameViewport->RemoveViewportWidgetContent(Root.ToSharedRef());
    ClearLobby();
    Root.Reset();
    Rows.Reset(); PreviewBox.Reset(); PreviewText.Reset(); DetailsBox.Reset(); DetailsText.Reset();
    ScreenOverlay.Reset(); ScreenWords.Reset(); Presentation = {};
    HistoryView.Reset();
    Bar.Reset();
    Buttons.Reset();
    Super::EndPlay(Reason);
}

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRpgRecordHiddenTest, "RpgClient.RpgBoard.Panel.RecordHiddenByDefault", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRpgRecordHiddenTest::RunTest(const FString& Parameters)
{
    FRpgPanelModel Model;
    Model.Record.Add(TEXT("engine beat"));
    TestTrue(TEXT("record present in the display model"), !Model.Record.IsEmpty());
    return TestFalse(TEXT("record not displayed by default"), ShowRecord());
}
#endif

#if WITH_DEV_AUTOMATION_TESTS
#define RPG_HUD_TEST(Class, Name) \
    IMPLEMENT_SIMPLE_AUTOMATION_TEST(Class, "RpgClient.RpgBoard.Panel." Name, \
        EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

RPG_HUD_TEST(FBarBottomTest, "BarIsAnchoredToTheBottom")
bool FBarBottomTest::RunTest(const FString& Parameters)
{
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
    auto* Hud = World->SpawnActor<ARpgHud>();
    Hud->RebuildWidgets({});
    const auto& Slot = static_cast<const SOverlay::FOverlaySlot&>(Hud->Root->GetChildren()->GetSlotAt(0));
    TestTrue(TEXT("bar parent anchored bottom"), Slot.GetVerticalAlignment() == VAlign_Bottom);
    const auto* Children = Hud->Rows->GetChildren();
    TestTrue(TEXT("history has its own overlay outside the bar"), Children->Num() == 1 && Hud->HistoryView.IsValid() &&
        &Children->GetChildAt(0).Get() == Hud->Bar.Get());
    World->DestroyWorld(false);
    return !HasAnyErrors();
}

RPG_HUD_TEST(FPanelDebugTabTest, "DebugTabOnlyWhenDeveloperMode")
bool FPanelDebugTabTest::RunTest(const FString& Parameters)
{
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
    auto* Hud = World->SpawnActor<ARpgHud>();
    IConsoleVariable* Record = IConsoleManager::Get().FindConsoleVariable(TEXT("rpg.hud.record"));
    const int32 Saved = Record->GetInt();
    Record->Set(0);
    Hud->RebuildWidgets({});
    TestFalse(TEXT("no Debug tab with cvar off"), Hud->bRecordVisible);
    Record->Set(1);
    Hud->RebuildWidgets({});
    TestTrue(TEXT("Debug is offered in the reader with cvar on"), Hud->bRecordVisible);
    Record->Set(Saved);
    World->DestroyWorld(false);
    return !HasAnyErrors();
}

RPG_HUD_TEST(FCommitRightTest, "CommitSlotStaysRight")
bool FCommitRightTest::RunTest(const FString& Parameters)
{
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
    auto* Hud = World->SpawnActor<ARpgHud>();
    for (const FRpgVerbButton& Commit : {FRpgVerbButton{URpgPlay::WaitVerb, TEXT("Wait"), true, {}, true},
                                      FRpgVerbButton{3, TEXT("End Turn"), false, {}, true}})
    {
        FRpgPanelModel Model;
        Model.Verbs = {{2, TEXT("Other"), true, {}}, Commit};
        Hud->RebuildWidgets(Model);
        auto* Children = Hud->Bar->GetChildren();
        TestTrue(TEXT("commit button is last in the bar"), Children->Num() == 3 &&
            &Children->GetChildAt(2).Get() == Hud->Buttons.Last().Value.Get() && Hud->Buttons.Last().Key == Commit.Label);
    }
    World->DestroyWorld(false);
    return !HasAnyErrors();
}

RPG_HUD_TEST(FRpgScreenViewportTest, "AuthoredWordsCoverTheViewportWithoutTakingControls")
bool FRpgScreenViewportTest::RunTest(const FString&)
{
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
    auto* Hud = World->SpawnActor<ARpgHud>();
    FRpgPanelModel Model;
    Model.Presentation.Fade = 1.f;
    Model.Presentation.bWords = true;
    Model.Presentation.Words = TEXT("The guards march you to the cells.");
    Model.Verbs = {{URpgPlay::WaitVerb, TEXT("Wait"), true, {}, true}};
    Hud->RebuildWidgets(Model);
    TestTrue(TEXT("the authored cue has a full-screen Slate cover"), Hud->ScreenOverlay.IsValid() && Hud->ScreenOverlay->GetVisibility().IsVisible() && !Hud->ScreenOverlay->GetVisibility().IsHitTestVisible());
    TestEqual(TEXT("the viewport preserves the exact authored words"), Hud->ScreenWords->GetText().ToString(), Model.Presentation.Words);
    TestTrue(TEXT("the normal controls remain below the non-interactive cover"), Hud->Bar.IsValid() && Hud->Buttons.ContainsByPredicate([](const auto& Pair) { return Pair.Key == TEXT("Wait") && Pair.Value->IsEnabled(); }));
    World->DestroyWorld(false);
    return !HasAnyErrors();
}
#endif

void ARpgHud::ClearLobby()
{
    if (Root && LobbyScreen) Root->RemoveSlot(LobbyScreen.ToSharedRef());
    LobbyScreen.Reset();
    LobbyRectName.Reset();
    JoinCodeInput.Reset();
}

void ARpgHud::SetLobby(URpgLobby* Lobby, const FRpgLobbyModel& Model)
{
    if (!GEngine || !GEngine->GameViewport) return;
    const bool bAttach = !Root;
    if (!Root) Root = SNew(SOverlay).Visibility(EVisibility::SelfHitTestInvisible);
    if (LobbyScreen) Root->RemoveSlot(LobbyScreen.ToSharedRef());
    const TWeakObjectPtr<URpgLobby> Weak(Lobby);
    const auto RowsBox = SNew(SVerticalBox).IsEnabled(!Model.bBusy);
    const auto Label = [](const FString& Text) {
        return SNew(STextBlock).Text(FText::FromString(Text)).AutoWrapText(true);
    };
    const auto Action = [Weak](const FString& Name, TFunction<void(URpgLobby&)> Intent, bool bEnabled = true, const FString& Why = FString()) {
        return SNew(SButton).Text(FText::FromString(Name)).IsEnabled(bEnabled).ToolTipText(FText::FromString(Why))
            .OnClicked_Lambda([Weak, Intent = MoveTemp(Intent)] {
                if (auto* Owner = Weak.Get()) Intent(*Owner);
                return FReply::Handled();
            });
    };
    const auto Add = [&RowsBox](const TSharedRef<SWidget>& Widget) {
        RowsBox->AddSlot().AutoHeight().Padding(0.f, 3.f)[Widget];
    };
    const auto ComboBox = [Label](const FString& Placeholder, const FString& Current, const TArray<FRpgLobbyOption>& Options,
                            TFunction<void(const FString&)> Pick, bool bEnabled = true) -> TSharedRef<SWidget> {
        using FOption = TSharedPtr<FRpgLobbyOption>;
        const auto Source = MakeShared<TArray<FOption>>();
        FOption Selected;
        for (const auto& Option : Options)
        {
            const auto Item = MakeShared<FRpgLobbyOption>(Option);
            Source->Add(Item);
            if (Option.Ref == Current) Selected = Item;
        }
        const auto Caption = Label(Selected ? Selected->Name : Placeholder);
        return SNew(SComboBox<FOption>).OptionsSource(&Source.Get()).InitiallySelectedItem(Selected).IsEnabled(bEnabled)
            .OnGenerateWidget_Lambda([Label](FOption Item) -> TSharedRef<SWidget> { return Label(Item ? Item->Name : FString()); })
            .OnSelectionChanged_Lambda([Source, Pick = MoveTemp(Pick), Caption](FOption Item, ESelectInfo::Type How) {
                if (Item && How != ESelectInfo::Direct && Source->Contains(Item))
                {
                    Caption->SetText(FText::FromString(Item->Name));
                    Pick(Item->Ref);
                }
            })[Caption];
    };
    switch (Model.Screen)
    {
    case ERpgLobbyScreen::Characters:
        LobbyRectName = TEXT("character");
        Add(Label(TEXT("CHARACTER SELECT")));
        if (Model.bConfirmAbandon)
        {
            Add(Label(TEXT("End this solo encounter? You keep your character and can choose another dungeon.")));
            Add(Action(TEXT("Keep run"), [](URpgLobby& Owner) { Owner.CancelAbandon(); }, !Model.bBusy));
            Add(Action(TEXT("Abandon run"), [](URpgLobby& Owner) { Owner.ConfirmAbandon(); }, !Model.bBusy));
            break;
        }
        for (const auto& Figure : Model.Characters)
        {
            FString Class = Figure.Class;
            Class.RemoveFromStart(TEXT("CLASS_"));
            Add(SNew(SHorizontalBox)
                + SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
                    [Label(FString::Printf(TEXT("%s · %s · Level %d"), *Figure.Name, *Class, Figure.Level))]
                + SHorizontalBox::Slot().AutoWidth()
                    [Action(TEXT("PLAY"), [Id = Figure.Id](URpgLobby& Owner) { Owner.PlayCharacter(Id); })]);
        }
        if (!Model.ResumeSession.IsEmpty())
        {
            Add(Label(FString::Printf(TEXT("You have a seat in %s"), *Model.ResumeSession)));
            Add(Action(TEXT("REJOIN"), [](URpgLobby& Owner) { Owner.Resume(); }, !Model.bBusy));
            if (!Model.SoloRoom.IsEmpty())
                Add(Action(TEXT("Abandon run…"), [](URpgLobby& Owner) { Owner.AskAbandon(); }, !Model.bBusy));
        }
        Add(Action(TEXT("CREATE"), [](URpgLobby& Owner) { Owner.BeginCreate(); }));
        break;
    case ERpgLobbyScreen::Draft:
    {
        LobbyRectName = TEXT("draft");
        Add(Label(TEXT("CREATE CHARACTER")));
        using FSetter = void (URpgLobby::*)(FString);
        for (const auto& Field : Model.DraftFields())
        {
            FString Current;
            FSetter Set = nullptr;
            const TArray<FRpgLobbyCatalogItem>* Options = nullptr;
            if (Field == TEXT("name")) { Current = Model.Draft.Name; Set = &URpgLobby::SetDraftName; }
            else if (Field == TEXT("race")) { Current = Model.Draft.Race; Set = &URpgLobby::SetDraftRace; Options = &Model.Draft.Races; }
            else if (Field == TEXT("class")) { Current = Model.Draft.Class; Set = &URpgLobby::SetDraftClass; Options = &Model.Draft.Classes; }
            else if (Field == TEXT("background")) { Current = Model.Draft.Background; Set = &URpgLobby::SetDraftBackground; Options = &Model.Draft.Backgrounds; }
            if (Field == TEXT("ability scores"))
            {
                static const TCHAR* Labels[] = {TEXT("STR"), TEXT("DEX"), TEXT("CON"), TEXT("INT"), TEXT("WIS"), TEXT("CHA")};
                const auto Scores = SNew(SHorizontalBox);
                for (int32 Index = 0; Index < UE_ARRAY_COUNT(Labels); ++Index)
                {
                    Scores->AddSlot().FillWidth(1.f).Padding(1.f)
                        [SNew(SVerticalBox)
                            + SVerticalBox::Slot().AutoHeight()[Label(Labels[Index])]
                            + SVerticalBox::Slot().AutoHeight()[SNew(SNumericEntryBox<int32>).MinDesiredValueWidth(25.f)
                                .Value_Lambda([Weak, Index]() -> TOptional<int32> {
                                    if (const auto* Owner = Weak.Get()) return Owner->Model().Draft.Scores[Index];
                                    return {};
                                }).OnValueChanged_Lambda([Weak, Index](int32 Value) {
                                    if (auto* Owner = Weak.Get()) Owner->SetDraftScore(Index, Value);
                                })]];
                }
                Add(Label(Field));
                Add(Scores);
                continue;
            }
            if (!Set) continue;
            Add(Label(Field));
            const auto Pick = [Weak, Set](const FString& Value) { if (auto* Owner = Weak.Get()) (Owner->*Set)(Value); };
            if (Options && !Options->IsEmpty())
            {
                TArray<FRpgLobbyOption> Items;
                for (const auto& Option : *Options) Items.Add(Option.Item);
                Add(ComboBox(Field, Current, Items, Pick));
            }
            else if (Field == TEXT("name")) Add(SNew(SEditableTextBox).Text(FText::FromString(Current)).OnTextChanged_Lambda(
                [Pick](const FText& Value) { Pick(Value.ToString()); }));
            else Add(SNew(SEditableTextBox).Text(FText::FromString(Current)).OnTextCommitted_Lambda(
                [Pick](const FText& Value, ETextCommit::Type) { Pick(Value.ToString()); }));
            for (const auto& Choice : Model.Draft.VisibleChoices(Field))
            {
                Add(Label(Choice.Name.IsEmpty() ? Choice.Id : Choice.Name));
                const auto* Picks = Model.Draft.Picks.Find(Choice.Id);
                if (Choice.Options.IsEmpty()) Add(Label(TEXT("The engine did not list choices for this field.")));
                for (int32 Index = 0; Index < Choice.Count && !Choice.Options.IsEmpty(); ++Index)
                    Add(ComboBox(TEXT("Choose"), Picks && Picks->IsValidIndex(Index) ? (*Picks)[Index] : FString(), Choice.Options,
                        [Weak, Id = Choice.Id, Index](const FString& Ref) {
                            if (auto* Owner = Weak.Get()) Owner->SetDraftChoice(Id, Index, Ref);
                        }));
            }
        }
        Add(Action(TEXT("CREATE"), [](URpgLobby& Owner) { Owner.FinalizeDraft(); }));
        Add(Action(TEXT("Back"), [](URpgLobby& Owner) { Owner.Leave(); }));
        break;
    }
    case ERpgLobbyScreen::Entry:
        LobbyRectName = TEXT("entry");
        Add(Action(TEXT("CREATE LOBBY"), [](URpgLobby& Owner) { Owner.CreateLobby(); }));
        Add(SNew(SHorizontalBox)
            + SHorizontalBox::Slot().FillWidth(1.f)[SNew(SEditableTextBox).Text(FText::FromString(JoinCodeInput))
                .HintText(FText::FromString(TEXT("paste a join code")))
                .OnTextChanged_Lambda([this](const FText& Value) { JoinCodeInput = Value.ToString(); })]
            + SHorizontalBox::Slot().AutoWidth()[Action(TEXT("JOIN"), [this](URpgLobby& Owner) { Owner.JoinByCode(JoinCodeInput); })]);
        Add(Action(TEXT("Back"), [](URpgLobby& Owner) { Owner.Leave(); }));
        break;
    case ERpgLobbyScreen::Party:
    {
        LobbyRectName = TEXT("party");
        Add(Label(TEXT("PARTY")));
        Add(SNew(SHorizontalBox)
            + SHorizontalBox::Slot().FillWidth(1.f)[Label(FString(TEXT("Join code: ")) + Model.Code)]
            + SHorizontalBox::Slot().AutoWidth()[Action(TEXT("Copy"), [](URpgLobby& Owner) { Owner.CopyCode(); })]);
        bool bReady = false;
        for (const auto& Member : Model.Members)
        {
            const bool bYou = Member.Player == Model.Player;
            if (bYou) bReady = Member.bReady;
            Add(Label(Member.Name + (Member.bHost ? TEXT(" · Host") : TEXT("")) + (bYou ? TEXT(" · You") : TEXT(""))
                + (Member.bReady ? TEXT(" · Ready") : TEXT(" · Not ready"))
                + (Member.bConnected ? TEXT(" · Connected") : TEXT(" · Disconnected"))));
        }
        const bool bHost = Model.Player == Model.Host;
        Add(Label(TEXT("Dungeon")));
        TArray<FRpgLobbyOption> Dungeons;
        for (const auto& Dungeon : Model.Dungeons) Dungeons.Add({Dungeon.Key, Dungeon.Name});
        Add(ComboBox(TEXT("Choose a dungeon"), Model.ChosenDungeon, Dungeons,
            [Weak](const FString& Key) { if (auto* Owner = Weak.Get()) Owner->ChooseDungeon(Key); }, bHost && !Dungeons.IsEmpty()));
        Add(Action(bReady ? TEXT("UNREADY") : TEXT("READY UP"), [bReady](URpgLobby& Owner) { Owner.SetReady(!bReady); }, Model.bStreaming));
        if (bHost)
        {
            const FString Why = Model.StartRefusal();
            Add(Action(TEXT("START"), [](URpgLobby& Owner) { Owner.Start(); }, Why.IsEmpty(), Why));
            if (!Why.IsEmpty()) Add(Label(Why));
        }
        Add(Action(TEXT("Back"), [](URpgLobby& Owner) { Owner.Leave(); }));
        break;
    }
    }
    if (!Model.Error.IsEmpty()) Add(Label(Model.Error));
    LobbyScreen = SNew(SBox).WidthOverride(500.f).MaxDesiredHeight(600.f)
        [SNew(SBorder).BorderImage(&PanelBrush).Padding(14.f)[SNew(SScrollBox) + SScrollBox::Slot()[RowsBox]]];
    Root->AddSlot().HAlign(HAlign_Center).VAlign(VAlign_Center)[LobbyScreen.ToSharedRef()];
    if (bAttach) GEngine->GameViewport->AddViewportWidgetContent(Root.ToSharedRef(), 10);
}
