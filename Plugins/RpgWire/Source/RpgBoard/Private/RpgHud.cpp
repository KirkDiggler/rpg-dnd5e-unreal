#include "RpgHud.h"

#include "Brushes/SlateColorBrush.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/IConsoleManager.h"
#include "RpgLook.h"
#include "RpgPlay.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SButton.h"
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
void ARpgHud::SetPlay(URpgPlay* InPlay) { Play = InPlay; }

void ARpgHud::SetPanel(const FRpgPanelModel& Model)
{
    Panel = MakeShared<FRpgPanelModel>(Model);
    if (!GEngine || !GEngine->GameViewport) return;
    const bool bAttach = !Root;
    RebuildWidgets(Model);
    if (bAttach) GEngine->GameViewport->AddViewportWidgetContent(Root.ToSharedRef(), 10);
}

void ARpgHud::SelectDebug(bool bDebug)
{
    bDebugSelected = bDebug && ShowRecord();
    if (Panel) RebuildWidgets(*Panel);
}

void ARpgHud::RebuildWidgets(const FRpgPanelModel& Model)
{
    if (!Root)
    {
        Root = SNew(SOverlay).Visibility(EVisibility::SelfHitTestInvisible)
            + SOverlay::Slot().HAlign(HAlign_Fill).VAlign(VAlign_Bottom).Padding(12.f)
            [ SNew(SBorder).BorderImage(&PanelBrush).Padding(10.f)[ SAssignNew(Rows, SVerticalBox) ] ];
    }
    const float Scale = FMath::Max(RpgLook::kHudMinScale, FSlateApplication::Get().GetApplicationScale());
    FSlateFontInfo Font = FCoreStyle::Get().GetWidgetStyle<FTextBlockStyle>("NormalText").Font;
    Font.Size *= Scale;
    UE_LOG(LogRpgPlay, Display, TEXT("PANEL scale=%.2f"), Scale);
    Rows->ClearChildren();
    Buttons.Reset();
    DebugTab.Reset();
    bRecordVisible = ShowRecord();
    if (!bRecordVisible) bDebugSelected = false;

    Rows->AddSlot().AutoHeight().Padding(0.f, 0.f, 0.f, 5.f)[SAssignNew(EventFrame, SVerticalBox)];
    if (bRecordVisible)
    {
        EventFrame->AddSlot().AutoHeight()
        [
            SNew(SHorizontalBox)
            + SHorizontalBox::Slot().AutoWidth()
            [SNew(SButton).Text(FText::FromString(TEXT("History"))).IsEnabled(bDebugSelected)
                .OnClicked_Lambda([this] { SelectDebug(false); return FReply::Handled(); })]
            + SHorizontalBox::Slot().AutoWidth()
            [SAssignNew(DebugTab, SButton).Text(FText::FromString(TEXT("Debug"))).IsEnabled(!bDebugSelected)
                .OnClicked_Lambda([this] { SelectDebug(true); return FReply::Handled(); })]
        ];
    }
    EventFrame->AddSlot().AutoHeight()
    [SNew(SBox).MaxDesiredHeight(150.f)[SAssignNew(EventList, SScrollBox)]];
    const auto& Lines = bDebugSelected ? Model.Record : Model.Events;
    const int32 Start = bDebugSelected ? 0 : FMath::Max(0, Lines.Num() - 8);
    VisibleEvents = bDebugSelected ? 0 : Lines.Num() - Start;
    for (int32 Index = Start; Index < Lines.Num(); ++Index)
    {
        if (!bDebugSelected) UE_LOG(LogRpgPlay, Display, TEXT("EVENTS show %s"), *Lines[Index]);
        EventList->AddSlot()[SNew(STextBlock).Font(Font).Text(FText::FromString(Lines[Index])).AutoWrapText(true)];
    }
    EventList->ScrollToEnd();

    Rows->AddSlot().AutoHeight()[SAssignNew(Bar, SHorizontalBox)];
    TArray<FString> Members;
    Model.Standing.GetKeys(Members);
    Members.Sort();
    for (FString& Member : Members) Member += Model.Standing.FindRef(Member) == 2 ? TEXT(": downed") : TEXT(": up");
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
            .OnClicked_Lambda([Weak = Play, Id = Verb.Verb]
            {
                if (auto* Target = Weak.Get()) Target->PressVerb(Id);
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
    return Root && ((Bar && Contains(*Bar)) || (EventList && Contains(*EventList)));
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
    if (Bar) LogArea(*Bar, false, 0);
    if (EventList) LogArea(*EventList, true, VisibleEvents);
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

void ARpgHud::DrawHUD()
{
    Super::DrawHUD();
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
    Root.Reset();
    Rows.Reset();
    EventFrame.Reset();
    EventList.Reset();
    Bar.Reset();
    DebugTab.Reset();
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
    TestTrue(TEXT("log comes before bar"), Children->Num() == 2 &&
        &Children->GetChildAt(0).Get() == Hud->EventFrame.Get() && &Children->GetChildAt(1).Get() == Hud->Bar.Get());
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
    TestFalse(TEXT("no Debug tab with cvar off"), Hud->DebugTab.IsValid());
    Record->Set(1);
    Hud->RebuildWidgets({});
    TestTrue(TEXT("Debug tab created with cvar on"), Hud->DebugTab.IsValid());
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
#endif
