#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "RpgPlay.generated.h"

RPGBOARD_API DECLARE_LOG_CATEGORY_EXTERN(LogRpgPlay, Log, All);

class ARpgBoard;

struct FRpgVerbButton
{
    int32 Verb = 0;
    FString Label;
    bool bEnabled = false;
    FString Reason;
    bool bCommit = false;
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
    void PressVerb(int32 Verb);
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
    TFunction<void(int32, const FString&)> TestAct;
#endif
    TFunction<void()> OnFirstJoin;
    bool bJoining = false;
    bool bJoined = false;
    bool bReady = false;
    bool bActing = false;
    int32 ArmedVerb = 0;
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
