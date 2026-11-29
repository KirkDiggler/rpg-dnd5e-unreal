#include "RpgHud.h"

#include "Brushes/SlateColorBrush.h"
#include "Engine/Canvas.h"
#include "Layout/WidgetPath.h"
#include "Engine/Font.h"
#include "Engine/Texture2D.h"
#include "Misc/Paths.h"
#include "RpgManifest.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/IConsoleManager.h"
#include "RpgLook.h"
#include "RpgLobbyModel.h"
#include "RpgPlay.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/IToolTip.h"
#include "Widgets/Input/SComboBox.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SNumericEntryBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SScaleBox.h"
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

    const FSlateBrush NoBrush = [] { FSlateBrush Out; Out.DrawAs = ESlateBrushDrawType::NoDrawType; return Out; }();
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

void ARpgHud::SetStatus(const FString& Line)
{
    Status = Line;
    if (StatusText) StatusText->SetText(FText::FromString(Status));
}
void ARpgHud::SetPlay(URpgPlay* InPlay) { Play = InPlay; }

void ARpgHud::SetPanel(const FRpgPanelModel& Model)
{
    Panel = MakeShared<FRpgPanelModel>(Model);
    if (!GEngine || !GEngine->GameViewport) return;
    const bool bAttach = !Root;
    ClearLobby();
    RebuildWidgets(Model);
    if (bAttach) GEngine->GameViewport->AddViewportWidgetContent(Root.ToSharedRef(), 10);
}

void ARpgHud::SelectDebug(bool bDebug)
{
    bDebugSelected = bDebug && ShowRecord();
    if (Panel) RebuildWidgets(*Panel);
}

void ARpgHud::LoadSkin()
{
    if (bSkinAttempted) return;
    bSkinAttempted = true;
    const auto Manifest = FRpgManifest::Load(FPaths::ProjectConfigDir() / TEXT("RpgGameAssetsManifest.json"));
    const FString Border = Manifest.TexturePath(RpgLook::kHudBorderTexture);
    const FString Button = Manifest.TexturePath(RpgLook::kHudPlaqueTexture);
    const FString Font = Manifest.FontPath(RpgLook::kHudLabelFont);
    if (!Border.IsEmpty()) BorderTexture = LoadObject<UTexture2D>(nullptr, *Border);
    if (!Button.IsEmpty()) ButtonTexture = LoadObject<UTexture2D>(nullptr, *Button);
    if (!Font.IsEmpty()) LabelFont = LoadObject<UFont>(nullptr, *Font);
    const auto Brush = [](UTexture2D* Texture)
    {
        FSlateBrush Out;
        Out.DrawAs = ESlateBrushDrawType::Image;
        Out.SetResourceObject(Texture);
        Out.ImageSize = FVector2D(Texture->GetSizeX(), Texture->GetSizeY());
        return Out;
    };
    if (BorderTexture)
    {
        SkinBorder = Brush(BorderTexture);
        SkinBorder.DrawAs = ESlateBrushDrawType::Box;
        SkinBorder.Margin = FMargin(RpgLook::kHudFrameMargin);

        UE_LOG(LogRpgPlay, Display, TEXT("HUD skin border %s"), *Border);
    }
    if (ButtonTexture)
    {
        const FSlateBrush Normal = Brush(ButtonTexture);
        FSlateBrush Disabled = Normal;
        Disabled.TintColor = FSlateColor(FLinearColor(0.35f, 0.35f, 0.35f));
        SkinButtons = FButtonStyle(VerbStyle()).SetNormal(Normal).SetHovered(Normal).SetPressed(Normal).SetDisabled(Disabled);
        UE_LOG(LogRpgPlay, Display, TEXT("HUD skin button %s"), *Button);
    }
    if (LabelFont) UE_LOG(LogRpgPlay, Display, TEXT("HUD font %s"), *Font);
}

void ARpgHud::RebuildWidgets(const FRpgPanelModel& Model)
{
    LoadSkin();
    if (!Root) Root = SNew(SOverlay).Visibility(EVisibility::SelfHitTestInvisible);
    FVector2D Viewport(RpgLook::kHudReferenceWidth, RpgLook::kHudReferenceHeight);
    if (GEngine && GEngine->GameViewport)
    {
        FVector2D Actual;
        GEngine->GameViewport->GetViewportSize(Actual);
        if (Actual.X > 0 && Actual.Y > 0) Viewport = Actual;
    }
    const auto Window = GEngine && GEngine->GameViewport ? GEngine->GameViewport->GetWindow() : nullptr;
    const float Dpi = FMath::Max(0.5f, FSlateApplication::Get().GetApplicationScale() *
        (Window ? Window->GetDPIScaleFactor() : 1.f));
    const float Scale = FMath::Clamp(float(Viewport.Y / RpgLook::kHudReferenceHeight) / Dpi, RpgLook::kHudMinScale, RpgLook::kHudMaxScale);
    if (!Rows) Root->AddSlot().HAlign(HAlign_Fill).VAlign(VAlign_Bottom).Padding(10.f * Scale)
        [SAssignNew(Rows, SVerticalBox)];
    FSlateFontInfo Font = FCoreStyle::Get().GetWidgetStyle<FTextBlockStyle>("NormalText").Font;
    Font.Size *= Scale * RpgLook::kHudLabelScale;
    if (LabelFont) Font = FSlateFontInfo(LabelFont, Font.Size);
    const auto* ButtonStyle = ButtonTexture ? &SkinButtons : &VerbStyle();
    UE_LOG(LogRpgPlay, Display, TEXT("PANEL scale=%.2f"), Scale);
    if (EventFrame) Rows->RemoveSlot(EventFrame.ToSharedRef());
    Buttons.Reset();
    DebugTab.Reset();
    bRecordVisible = ShowRecord();
    if (!bRecordVisible) bDebugSelected = false;

    Rows->InsertSlot(0).AutoHeight().Padding(0.f, 0.f, 0.f, 5.f * Scale)[SAssignNew(EventFrame, SVerticalBox)];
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
    [SNew(SBox).MaxDesiredHeight(150.f * Scale)[SAssignNew(EventList, SScrollBox)]];
    const auto& Lines = bDebugSelected ? Model.Record : Model.Events;
    const int32 Start = bDebugSelected ? 0 : FMath::Max(0, Lines.Num() - 8);
    VisibleEvents = bDebugSelected ? 0 : Lines.Num() - Start;
    for (int32 Index = Start; Index < Lines.Num(); ++Index)
    {
        if (!bDebugSelected) UE_LOG(LogRpgPlay, Display, TEXT("EVENTS show %s"), *Lines[Index]);
        EventList->AddSlot()[SNew(STextBlock).Font(Font).Text(FText::FromString(Lines[Index])).AutoWrapText(true)];
    }
    EventList->ScrollToEnd();

    if (!Bar)
    {
        Rows->AddSlot().AutoHeight()[SAssignNew(BarLayer, SOverlay)];
        BarLayer->AddSlot().HAlign(HAlign_Fill).VAlign(VAlign_Fill)
            [SAssignNew(PanelBorder, SBorder).Visibility(EVisibility::HitTestInvisible)
                .BorderImage(BorderTexture ? &SkinBorder : &PanelBrush).Padding(0.f)];
        BarLayer->AddSlot().HAlign(HAlign_Fill).VAlign(VAlign_Fill)
            [SNew(SBorder).BorderImage(&NoBrush).Padding(0.f)
                .OnMouseButtonDown_Lambda([](const FGeometry&, const FPointerEvent& Event) {
                    return Event.GetEffectingButton() == EKeys::LeftMouseButton ? FReply::Handled() : FReply::Unhandled();
                })[SAssignNew(Bar, SHorizontalBox)]];
        Bar->AddSlot().FillWidth(1.f).VAlign(VAlign_Center).Padding(10.f * Scale, 0.f)
        [
            SNew(SVerticalBox)
            + SVerticalBox::Slot().AutoHeight()[SAssignNew(StatusText, STextBlock).AutoWrapText(true)]
            + SVerticalBox::Slot().AutoHeight()[SNew(SBox).MaxDesiredHeight(72.f * Scale)
                [SNew(SScrollBox) + SScrollBox::Slot()[SAssignNew(MembersText, STextBlock).AutoWrapText(true)]]]
        ];
        Bar->AddSlot().AutoWidth().VAlign(VAlign_Center)[SAssignNew(ActionColumn, SVerticalBox)];
        ActionColumn->AddSlot().AutoHeight().HAlign(HAlign_Center)[SAssignNew(VerbBox, SHorizontalBox)];
        ActionColumn->AddSlot().AutoHeight().HAlign(HAlign_Center)[SAssignNew(OptionBox, SVerticalBox)];
        Bar->AddSlot().FillWidth(1.f).HAlign(HAlign_Right).VAlign(VAlign_Center)[SAssignNew(CommitBox, SHorizontalBox)];
    }
    StatusText->SetFont(Font);
    StatusText->SetText(FText::FromString(Status));
    TArray<FString> Members;
    Model.Standing.GetKeys(Members);
    Members.Sort();
    for (FString& Member : Members) Member += Model.Standing.FindRef(Member) == 2 ? TEXT(": downed") : TEXT(": up");
    MembersText->SetFont(Font);
    MembersText->SetText(FText::FromString(FString::Join(Members, TEXT(" · "))));
    const float Count = FMath::Max(1, Model.Verbs.Num());
    const float PlaqueWidth = ButtonTexture ? FMath::Min(float(ButtonTexture->GetSizeX()), float(Viewport.X / Dpi * RpgLook::kHudPlaqueWidthFraction) / Count) : 0.f;
    const float PlaqueHeight = ButtonTexture ? PlaqueWidth * ButtonTexture->GetSizeY() / ButtonTexture->GetSizeX() : 0.f;
    TSet<FString> Wanted;
    const auto Reconcile = [&](const FString& Key, const FString& Id, const FString& Label, bool bEnabled,
                               const FString& Reason, bool bCommit, bool bOption)
    {
        Wanted.Add(Key);
        auto& Row = ActionWidgets.FindOrAdd(Key);
        if (!Row.Button)
        {
            Row.Button = SNew(SButton).ButtonStyle(ButtonStyle).IsFocusable(false)
                .ContentPadding(ButtonTexture ? FMargin(5.f * Scale, 0.f) : FMargin(RpgLook::kHudButtonPaddingX * Scale, RpgLook::kHudButtonPaddingY * Scale))
                .OnClicked_Lambda([Owner = TWeakObjectPtr<ARpgHud>(this), Key, bOption]
                {
                    if (auto* Hud = Owner.Get())
                        if (const auto* Current = Hud->ActionWidgets.Find(Key))
                            if (auto* Target = Hud->Play.Get())
                            {
                                const FString CurrentId = Current->Id;
                                if (bOption) Target->PressOption(CurrentId); else Target->PressVerb(CurrentId);
                            }
                    return FReply::Handled();
                })[SAssignNew(Row.Plaque, SBox)
                    [SNew(SScaleBox).Stretch(EStretch::ScaleToFit).StretchDirection(EStretchDirection::DownOnly)
                        [SAssignNew(Row.Text, STextBlock).ColorAndOpacity(FLinearColor::White)]]];
            if (bOption) OptionBox->AddSlot().AutoHeight()[Row.Button.ToSharedRef()];
            else (bCommit ? CommitBox : VerbBox)->AddSlot().AutoWidth().Padding(2.f, 0.f)[Row.Button.ToSharedRef()];
        }
        if (ButtonTexture)
        {
            Row.Plaque->SetWidthOverride(FMath::Max(1.f, (bOption ? PlaqueWidth * 2.f : PlaqueWidth) - 10.f * Scale));
            Row.Plaque->SetHeightOverride(PlaqueHeight);
        }
        Row.Id = Id;
        Row.Text->SetFont(Font);
        Row.Text->SetText(FText::FromString(Label));
        Row.Button->SetEnabled(bEnabled);
        Row.Button->SetToolTipText(FText::FromString(Reason));
        Buttons.Emplace(Label, Row.Button);
    };
    for (const auto& Verb : Model.Verbs)
    {
        const FString Key = FString::Printf(TEXT("verb:%d:%s"), Verb.Verb, *Verb.DeclarationId);
        Reconcile(Key, Verb.DeclarationId, Verb.Label, Verb.bEnabled, Verb.Reason, Verb.bCommit, false);
    }
    for (const auto& Option : Model.Options)
        Reconcile(TEXT("option:") + Option.Id, Option.Id, Option.Label, Option.bEnabled, {}, false, true);
    for (auto It = ActionWidgets.CreateIterator(); It; ++It)
    {
        if (Wanted.Contains(It.Key())) continue;
        const auto Widget = It.Value().Button.ToSharedRef();
        if (It.Key().StartsWith(TEXT("option:"))) OptionBox->RemoveSlot(Widget);
        else
        {
            VerbBox->RemoveSlot(Widget);
            CommitBox->RemoveSlot(Widget);
        }
        It.RemoveCurrent();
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

static bool SendPanelPointer(const TSharedRef<SWindow>& Window, const FVector2D& Centre, bool bDown)
{
    auto& Slate = FSlateApplication::Get();
    const FVector2D Prior = Slate.GetCursorPos();
    const FPointerEvent Motion(0, Centre, Prior, Slate.GetPressedMouseButtons(), FKey(), 0.f, Slate.GetModifierKeys());
    Slate.ProcessMouseMoveEvent(Motion);
    TSet<FKey> Pressed = Slate.GetPressedMouseButtons();
    if (bDown) Pressed.Add(EKeys::LeftMouseButton); else Pressed.Remove(EKeys::LeftMouseButton);
    const FPointerEvent Event(0, Centre, Centre, Pressed, EKeys::LeftMouseButton, 0.f, Slate.GetModifierKeys());
    return bDown ? Slate.ProcessMouseButtonDownEvent(Window->GetNativeWindow(), Event) : Slate.ProcessMouseButtonUpEvent(Event);
}

void ARpgHud::DebugPointer(const FString& Label, bool bDown)
{
    if (Label == TEXT("refresh") && Panel) { RebuildWidgets(*Panel); return; }
    if (!GEngine || !GEngine->GameViewport) return;
    const auto Window = GEngine->GameViewport->GetWindow();
    if (!Window) return;
    const auto* Entry = Buttons.FindByPredicate([&](const auto& Pair) { return Pair.Key.Equals(Label, ESearchCase::IgnoreCase); });
    if (!Entry) return;
    const auto Area = PanelArea(*Entry->Value);
    if (!Area.bIsValid) return;
    FString Reason;
    if (Panel && Entry->Value->GetToolTip() && !Entry->Value->GetToolTip()->IsEmpty())
        if (const auto* Row = Panel->Verbs.FindByPredicate([&](const auto& Verb) { return Verb.Label == Entry->Key; }))
            Reason = Row->Reason;
    const auto Origin = Window->GetPositionInScreen();
    const auto Centre = Area.GetCenter() - Origin;
    UE_LOG(LogRpgPlay, Display, TEXT("POINTER %s %s enabled=%d x=%.1f y=%.1f why=%s"), bDown ? TEXT("down") : TEXT("up"),
        *Entry->Key, int32(Entry->Value->IsEnabled()), Centre.X, Centre.Y, *Reason);
    SendPanelPointer(Window.ToSharedRef(), Area.GetCenter(), bDown);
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
    if (PanelBorder && BorderTexture)
    {
        const auto Area = PanelArea(*PanelBorder);
        if (Area.bIsValid)
        {
            const FVector2D A = Area.Min - Origin, B = Area.Max - Origin;
            UE_LOG(LogRpgPlay, Display, TEXT("PANEL skin-border %d %d %d %d box=%d"),
                FMath::RoundToInt32(A.X), FMath::RoundToInt32(A.Y), FMath::RoundToInt32(B.X), FMath::RoundToInt32(B.Y), int32(SkinBorder.DrawAs == ESlateBrushDrawType::Box));
        }
    }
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
    ClearLobby();
    Root.Reset();
    PanelBorder.Reset();
    BarLayer.Reset();
    Rows.Reset();
    ActionWidgets.Empty();
    VerbBox.Reset();
    OptionBox.Reset();
    CommitBox.Reset();
    ActionColumn.Reset();
    StatusText.Reset();
    MembersText.Reset();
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

namespace
{
    struct FPointerTestWindow
    {
        IConsoleVariable* HeadlessDrawing = IConsoleManager::Get().FindConsoleVariable(TEXT("Slate.SkipWidgetDrawingInHeadlessMode"));
        int32 Previous = HeadlessDrawing->GetInt();
        TSharedRef<SWindow> Window;
        explicit FPointerTestWindow(const TSharedRef<SWidget>& Content)
            : Window(SNew(SWindow).ClientSize(FVector2D(1280, 720))[Content])
        {
            HeadlessDrawing->Set(0);
            auto& Slate = FSlateApplication::Get();
            Slate.AddWindow(Window);
            if (!FApp::CanEverRender())
            {
                Window->SetCachedScreenPosition(FVector2D(24, 24));
                Window->SetCachedSize(FVector2D(1280, 720));
            }
            Slate.ForceRedrawWindow(Window);
            Slate.ForceRedrawWindow(Window);
        }
        ~FPointerTestWindow()
        {
            FSlateApplication::Get().RequestDestroyWindow(Window);
            HeadlessDrawing->Set(Previous);
        }
    };
}

RPG_HUD_TEST(FPersistentButtonsTest, "ButtonsSurviveARebuild")
bool FPersistentButtonsTest::RunTest(const FString& Parameters)
{
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
    auto* Hud = World->SpawnActor<ARpgHud>();
    Hud->bSkinAttempted = true; // The hit grid is tested even without licensed content.
    FRpgPanelModel Model;
    Model.Verbs.Add({4, TEXT("Dodge"), true, {}, false, TEXT("dodge"), ERpgVerbKind::Activate});
    Hud->RebuildWidgets(Model);
    int32 Clicks = 0;
    const auto Button = Hud->Buttons[0].Value;
    Button->SetOnClicked(FOnClicked::CreateLambda([&] { ++Clicks; return FReply::Handled(); }));
    const FPointerTestWindow Host(Hud->Root.ToSharedRef());
    auto& Slate = FSlateApplication::Get();
    const auto Window = Host.Window;
    const auto Area = PanelArea(*Button);
    TestTrue(TEXT("valid button rect"), Area.bIsValid);
    if (Area.bIsValid)
    {
        SendPanelPointer(Window, Area.GetCenter(), true);
        TestTrue(TEXT("pointer down reached the original button"), Button->IsPressed());
        Hud->SetStatus(TEXT("engine status changed"));
        Hud->RebuildWidgets(Model);
        Slate.ForceRedrawWindow(Window);
        SendPanelPointer(Window, Area.GetCenter(), false);
        TestTrue(TEXT("button identity survives status update"), Hud->Buttons[0].Value == Button);
        TestEqual(TEXT("press through refresh clicks once"), Clicks, 1);
    }
    World->DestroyWorld(false);
    return !HasAnyErrors();
}

RPG_HUD_TEST(FFrameHitTest, "FrameDoesNotCoverButtons")
bool FFrameHitTest::RunTest(const FString& Parameters)
{
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
    auto* Hud = World->SpawnActor<ARpgHud>();
    Hud->bSkinAttempted = true; // The hit grid is tested even without licensed content.
    FRpgPanelModel Model;
    Model.Verbs = {{4, TEXT("Dodge"), true, {}, false, TEXT("dodge"), ERpgVerbKind::Activate},
                   {10, TEXT("Say"), true, {}, false, TEXT("say"), ERpgVerbKind::Speak},
                   {4, TEXT("Help"), false, TEXT("no target"), false, TEXT("help"), ERpgVerbKind::Activate}};
    Hud->RebuildWidgets(Model);
    const FPointerTestWindow Host(Hud->Root.ToSharedRef());
    auto& Slate = FSlateApplication::Get();
    const auto Window = Host.Window;
    for (const auto& Pair : Hud->Buttons)
    {
        const auto Area = PanelArea(*Pair.Value);
        const auto Hit = Slate.LocateWindowUnderMouse(Area.GetCenter(), {Window}, true);
        bool bHit = false;
        FString Widgets;
        for (int32 Index = 0; Index < Hit.Widgets.Num(); ++Index) Widgets += TEXT(" ") + Hit.Widgets[Index].Widget->GetTypeAsString();
        if (!Hit.IsValid()) Widgets = TEXT("no hit path");
        for (int32 Index = 0; Index < Hit.Widgets.Num(); ++Index) bHit |= &Hit.Widgets[Index].Widget.Get() == Pair.Value.Get();
        TestTrue(*FString::Printf(TEXT("centre hits %s, not the frame (%s at %s)"), *Pair.Key, *Widgets, *Area.GetCenter().ToString()), Area.bIsValid && bHit);
    }
    World->DestroyWorld(false);
    return !HasAnyErrors();
}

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
        &Children->GetChildAt(0).Get() == Hud->EventFrame.Get() && &Children->GetChildAt(1).Get() == Hud->BarLayer.Get());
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
            &Children->GetChildAt(2).Get() == Hud->CommitBox.Get() && Hud->CommitBox->GetChildren()->Num() == 1 &&
            &Hud->CommitBox->GetChildren()->GetChildAt(0).Get() == Hud->Buttons.Last().Value.Get() && Hud->Buttons.Last().Key == Commit.Label);
    }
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
            Add(Action(TEXT("REJOIN"), [](URpgLobby& Owner) { Owner.Resume(); }));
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
