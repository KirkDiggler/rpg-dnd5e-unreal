#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "RpgPlay.generated.h"

RPGBOARD_API DECLARE_LOG_CATEGORY_EXTERN(LogRpgPlay, Log, All);

class ARpgBoard;

enum class ERpgVerbKind : uint8 { Attack, Activate, Speak, Commit };

struct FRpgVerbButton
{
    int32 Verb = 0;
    FString Label;
    bool bEnabled = false;
    FString Reason;
    bool bCommit = false;
    FString DeclarationId;
    ERpgVerbKind Kind = ERpgVerbKind::Commit;
    bool bNeedsTarget = false;
};

struct FRpgOptionButton
{
    FString Id, Label;
    bool bEnabled = false;
};

struct FRpgPanelModel
{
    FString TurnMember;
    bool bMyTurn = false;
    int32 Clock = 0;
    TArray<FRpgVerbButton> Verbs;
    TMap<FString, int32> Standing;
    TArray<FString> Record;
    TArray<FString> Events;
    TArray<FRpgOptionButton> Options;
};

struct RPGBOARD_API FRpgTarget
{
    FString Address, Session, Member, Player, ShotOnJoin;
    static bool Parse(const FString& CommandLine, FRpgTarget& Out, FString& Why);
};

UCLASS()
class RPGBOARD_API URpgPlay final : public UObject
{
    GENERATED_BODY()

public:
    static constexpr int32 WaitVerb = -1; // a commit-slot action, not a wire declaration
    using FPanel = TFunction<void(const FRpgPanelModel&)>;
    FPanel OnPanel;
    void Wait();
    using FStatus = TFunction<void(const FString&)>;
    using FReady = TFunction<void(bool Ok, const FString& Detail)>;
    using FLeft = TFunction<void()>;

    static URpgPlay* Create(UObject* Outer, ARpgBoard* Board, FStatus OnStatus, FReady OnReady, FLeft OnLeft);
    void Join(const FRpgTarget& Target);
    void SetOnFirstJoin(TFunction<void()> OnFirstJoin);
    void ClickCell(const FIntPoint& Cell);
    void ClickFigure(const FString& Member);
    void EndTurn();
    void SetLevel(int32 Level);
    void StepLevel(int32 Direction);
    void WheelStep(float Value, bool bOverPanel);
    void Rotate(float Degrees);
    void Orbit(float Yaw, float Pitch);
    void Pan(float Dx, float Dy);
    void ToggleFollow();
    void CancelSelection();
    void CancelOrLeave();
    void PressVerb(const FString& DeclarationId);
    void PressOption(const FString& OptionId);
    void DebugPressVerb(const FString& Label);
    void Leave();
    bool WhoseTurn(FString& Out) const;
    void ReportStatus() const;
    void BeginDestroy() override;

private:
    struct FState;
    struct FAct;
    TSharedPtr<FState, ESPMode::ThreadSafe> State;
    UPROPERTY() TObjectPtr<ARpgBoard> Board;
    FStatus OnStatus;
    FReady OnReady;
    FLeft OnLeft;
    FString TurnMember;
    FString LastWords;
    TArray<FString> Record;
    TArray<FString> Events;
    FString WaitReason;
    void AddRecord(const FString& Line);
    FRpgPanelModel BuildPanel() const;
#if WITH_DEV_AUTOMATION_TESTS
    friend class FRpgPanelAttackTest;
    friend class FRpgPanelStandingTest;
    friend class FRpgPanelActivateOffersTest;
    friend class FRpgPanelHelpTest;
    friend class FRpgPanelSpeakTest;
    friend class FRpgPanelRevisionTest;
    friend class FRpgPanelPendingTest;
    TFunction<void(const FAct&)> TestAct;
#endif
    TFunction<void()> OnFirstJoin;
    bool bJoining = false;
    bool bJoined = false;
    bool bReady = false;
    bool bActing = false;
    int32 ArmedVerb = 0;
    FString ArmedDeclaration, SpeakTarget;
    void PublishPanel();
    void SetActingFromTurn();
    void ApplySightingPosition(const FString& Member, bool bHasPosition);
    friend class FRpgShadowSightingTest;
    friend class FRpgShadowLayoutTest;
    bool bLeaving = false;

    void AcceptBeat(const FString& Beat, const FString& Fields, const FString& Act);
    void TryReady();
    void ApplySight(const TArray<FString>& Gained, const TArray<FString>& Lost);
    void RefreshBoard();
    void RefreshView();
    void ApplyCachedWord(const FString& Member);
    void FailJoin(const FString& Why);
    void Act(FAct Request);
    bool CanAct(const TCHAR* Input) const;
    void PublishStatus() const;
};
