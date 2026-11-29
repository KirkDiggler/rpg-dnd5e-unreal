#pragma once

#include "GameFramework/HUD.h"
#include "Styling/SlateTypes.h"
#include "RpgHud.generated.h"

class SWidget;
class SVerticalBox;
class SButton;
class STextBlock;
class SBox;
class SBorder;
class UTexture2D;
class UFont;
class SHorizontalBox;
class SScrollBox;
class URpgPlay;
class URpgLobby;
class SOverlay;
struct FRpgLobbyModel;
struct FRpgPanelModel;

UCLASS()
class RPGBOARD_API ARpgHud final : public AHUD
{
    GENERATED_BODY()

public:
    void SetStatus(const FString& Line);
    void SetPlay(URpgPlay* InPlay);
    void SetLobby(URpgLobby* Lobby, const FRpgLobbyModel& Model);
    void ClearLobby();
    void SetPanel(const FRpgPanelModel& Model);
    void LogPanelRects() const;
    void DebugPointer(const FString& Label, bool bDown);
    // ScreenPos is in Slate desktop coordinates, like widget geometry.
    bool PointerIsOverPanel(const FVector2D& ScreenPos) const;
    void DrawHUD() override;
    void EndPlay(const EEndPlayReason::Type Reason) override;

private:
    FString Status;
    TWeakObjectPtr<URpgPlay> Play;
    TSharedPtr<SOverlay> Root;
    TSharedPtr<SWidget> LobbyScreen;
    FString LobbyRectName, JoinCodeInput;
    TSharedPtr<SVerticalBox> Rows;
    TSharedPtr<SBorder> PanelBorder;
    TSharedPtr<SOverlay> BarLayer;
    FSlateBrush SkinBorder;
    FButtonStyle SkinButtons;
    UPROPERTY() TObjectPtr<UTexture2D> BorderTexture;
    UPROPERTY() TObjectPtr<UTexture2D> ButtonTexture;
    UPROPERTY() TObjectPtr<UFont> LabelFont;
    bool bSkinAttempted = false;
    void LoadSkin();
    TSharedPtr<SVerticalBox> EventFrame;
    TSharedPtr<SScrollBox> EventList;
    TSharedPtr<SHorizontalBox> Bar, VerbBox, CommitBox;
    TSharedPtr<SVerticalBox> ActionColumn, OptionBox;
    TSharedPtr<STextBlock> StatusText, MembersText;
    struct FActionWidget
    {
        TSharedPtr<SButton> Button;
        TSharedPtr<STextBlock> Text;
        TSharedPtr<SBox> Plaque;
        FString Id;
    };
    TMap<FString, FActionWidget> ActionWidgets;
    TSharedPtr<SButton> DebugTab;
    bool bDebugSelected = false;
    int32 VisibleEvents = 0;
    void RebuildWidgets(const FRpgPanelModel& Model);
    void SelectDebug(bool bDebug);
#if WITH_DEV_AUTOMATION_TESTS
    friend class FBarBottomTest;
    friend class FPanelDebugTabTest;
    friend class FCommitRightTest;
    friend class FPersistentButtonsTest;
    friend class FFrameHitTest;
#endif
    TSharedPtr<FRpgPanelModel> Panel;
    TArray<TPair<FString, TSharedPtr<SButton>>> Buttons;
    bool bRecordVisible = false;
    bool bNeedsRects = false;
};
