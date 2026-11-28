#include "RpgHud.h"

#include "Brushes/SlateColorBrush.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/IConsoleManager.h"
#include "RpgLook.h"
#include "RpgPlay.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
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
    if (!Root)
    {
        Root = SNew(SOverlay).Visibility(EVisibility::SelfHitTestInvisible)
            + SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Top).Padding(12.f)
            [ SNew(SBorder).BorderImage(&PanelBrush).Padding(10.f)[ SAssignNew(Rows, SVerticalBox) ] ];
        GEngine->GameViewport->AddViewportWidgetContent(Root.ToSharedRef(), 10);
    }
    // Read the application scale at rebuild; even a 1280x720 preview needs a
    // larger panel than the default Slate text and hit targets.
    const float Scale = FMath::Max(RpgLook::kHudMinScale, FSlateApplication::Get().GetApplicationScale());
    FSlateFontInfo Font = FCoreStyle::Get().GetWidgetStyle<FTextBlockStyle>("NormalText").Font;
    Font.Size *= Scale;
    UE_LOG(LogRpgPlay, Display, TEXT("PANEL scale=%.2f"), Scale);
    Rows->ClearChildren();
    Buttons.Reset();
    Rows->AddSlot().AutoHeight()[ SNew(STextBlock).Font(Font).Text(FText::FromString(Status)) ];
    for (const auto& Verb : Model.Verbs)
    {
        TSharedPtr<SButton> Button;
        Rows->AddSlot().AutoHeight().Padding(0.f, 2.f)
        [
            SAssignNew(Button, SButton).ButtonStyle(&VerbStyle()).IsEnabled(Verb.bEnabled).IsFocusable(false)
            .ToolTipText(FText::FromString(Verb.Reason)).ContentPadding(FMargin(RpgLook::kHudButtonPaddingX * Scale, RpgLook::kHudButtonPaddingY * Scale))
            .OnClicked_Lambda([Weak = Play, Id = Verb.Verb]
            {
                if (auto* Target = Weak.Get()) Target->PressVerb(Id);
                return FReply::Handled();
            })
            [SNew(STextBlock).Font(Font).Text(FText::FromString(Verb.Label)).ColorAndOpacity(FLinearColor::White)]
        ];
        Buttons.Emplace(Verb.Label, Button);
    }
    TArray<FString> Members;
    Model.Standing.GetKeys(Members);
    Members.Sort();
    for (const FString& Member : Members)
        Rows->AddSlot().AutoHeight()[SNew(STextBlock).Font(Font).Text(FText::FromString(Member + (Model.Standing.FindRef(Member) == 2 ? TEXT(": downed") : TEXT(": up"))))];
    bRecordVisible = ShowRecord();
    if (bRecordVisible)
        for (const FString& Beat : Model.Record) Rows->AddSlot().AutoHeight()[SNew(STextBlock).Font(Font).Text(FText::FromString(Beat))];
    bNeedsRects = true;
}

void ARpgHud::LogPanelRects() const
{
    if (!Root || !GEngine || !GEngine->GameViewport) return;
    const auto Window = GEngine->GameViewport->GetWindow();
    if (!Window) return;
    const FVector2D Origin = Window->GetPositionInScreen();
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
