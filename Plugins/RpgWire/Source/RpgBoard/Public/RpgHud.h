#pragma once

#include "GameFramework/HUD.h"
#include "RpgPlay.h"
#include "RpgHud.generated.h"

class SWidget;
class SVerticalBox;
class SRpgHistoryView;
class SButton;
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
    bool CloseHistory();
    // ScreenPos is in Slate desktop coordinates, like widget geometry.
    bool PointerIsOverPanel(const FVector2D& ScreenPos) const;
    void PostRender() override;
    void DrawHUD() override;
    void EndPlay(const EEndPlayReason::Type Reason) override;

private:
    void DrawRoll();
    uint64 DrawnRoll = 0;
    float RollProgress = 0.f;
    FString Status;
    TWeakObjectPtr<URpgPlay> Play;
    TSharedPtr<SOverlay> Root;
    TSharedPtr<SWidget> LobbyScreen;
    FString LobbyRectName, JoinCodeInput;
    TSharedPtr<SVerticalBox> Rows, RestartBox;
    TSharedPtr<class SBorder> ScreenOverlay;
    TSharedPtr<class STextBlock> ScreenWords;
    FRpgShowFrame Presentation;
    ERpgRestart RestartStage = ERpgRestart::Hidden;
    FString RestartMessage;
    void ShowRestart(const FRpgPanelModel& Model);
    TSharedPtr<SRpgHistoryView> HistoryView;
    TArray<FRpgVerbButton> CachedVerbs;
    TArray<FRpgLineChoice> CachedChoices;
    TArray<FRpgTargetRow> CachedTargetRows;
    FString CachedSpeaker, CachedSelector, HoverSpeaker, KeySpeaker;
    TSharedPtr<class STextBlock> PreviewText;
    TSharedPtr<class SBox> PreviewBox, DetailsBox;
    TSharedPtr<class STextBlock> DetailsText;
    float CachedScale = 0.f;
    void MarkTargetRow(FString Member, bool Keyboard, bool Entering);
    FString CachedStatus, CachedStanding;
    TSharedPtr<SHorizontalBox> Bar;

    int32 VisibleEvents = 0;
    void RebuildWidgets(const FRpgPanelModel& Model);

#if WITH_DEV_AUTOMATION_TESTS
    friend class FBarBottomTest;
    friend class FPanelDebugTabTest;
    friend class FCommitRightTest;
    friend class FRpgScreenViewportTest;
#endif
    TSharedPtr<FRpgPanelModel> Panel;
    TArray<TPair<FString, TSharedPtr<SButton>>> Buttons;
    bool bRecordVisible = false;
    bool bNeedsRects = false;
};
