#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "RpgRestartPrompt.h"
#include "RpgInspection.h"
#include "RpgShow.h"
#include "RpgPlay.generated.h"

RPGBOARD_API DECLARE_LOG_CATEGORY_EXTERN(LogRpgPlay, Log, All);

class FJsonObject;
class ARpgBoard;
namespace rpgwire { struct Act; struct SeatOpening; struct RecordBeat; }

struct FRpgVerbButton
{
    int32 Verb = 0;
    FString Label;
    bool bEnabled = false;
    FString Reason;
    bool bCommit = false;
    FString Selector;
    bool operator==(const FRpgVerbButton&) const = default;
};

struct FRpgStoryCheck
{
    FString Label, Expression;
    int32 Total = 0, DieSize = 0;
    TOptional<int32> Against;
    TOptional<bool> Beaten;
    TArray<int32> Faces;
    TArray<TPair<FString, int32>> Modifiers;
    FString Summary(bool AgainstAC) const
    {
        FString Line = DieSize ? FString::Printf(TEXT("d%d: %d"), DieSize, Total) :
            (Label.IsEmpty() ? FString() : Label + TEXT(" ")) + FString::FromInt(Total);
        if (Against) Line += (AgainstAC ? FString(TEXT(" vs AC ")) : FString(TEXT(" vs DC "))) + FString::FromInt(*Against);
        if (Beaten && !AgainstAC) Line += *Beaten ? TEXT(" — beaten") : TEXT(" — not beaten");
        return Line;
    }
};

struct FRpgStoryEntry
{
    FString Group, Who, Kind, Sentence, Words, OtherRoll;
    TOptional<FRpgStoryCheck> Check;
    bool bCue = false;
    bool bRoutine = false; // visibility only; the seat retains the original row
    FString ReplyMember; // stable subject of live speech addressed to this seat
    bool bCatchUp = false;
    bool bSpeech = false; // a disclosed utterance, not narration or a check
    bool bAttackCheck = false;
};

struct FRpgTargetRow
{
    FString Member, Label;
    bool bAvailable = true;
    bool operator==(const FRpgTargetRow&) const = default;
};

struct FRpgLineChoice
{
    FString Member, Id, Label;
    uint64 Revision = 0;
    bool bEnabled = false;
    bool operator==(const FRpgLineChoice&) const = default;
};

enum class ERpgRollPhase { Hidden, Waiting, Rolling, Settled };
struct FRpgRollResult
{
    FRpgStoryCheck Check;
    FString Verdict;
};
struct FRpgRollCard
{
    uint64 Ticket = 0;
    ERpgRollPhase Phase = ERpgRollPhase::Hidden;
    TOptional<FRpgRollResult> Result;
};

struct FRpgPanelModel
{
    FString TurnMember;
    bool bMyTurn = false;
    int32 Clock = 0;
    TArray<FRpgVerbButton> Verbs;
    TMap<FString, int32> Standing;
    TArray<FString> Record;
    TSharedPtr<const TArray<FRpgStoryEntry>> History;
    TArray<FRpgLineChoice> Choices;
    TArray<FRpgTargetRow> TargetRows;
    FString SelectedSpeaker, TargetSelector;
    TSet<FString> ReplyMembers;
    TOptional<FRpgInspection> FocusedInfo, PinnedInfo;
    bool bHasPin = false;
    FString CompactText() const { return FocusedInfo ? FocusedInfo->Format(false) : FString(); }
    FString DetailsText() const { return PinnedInfo ? PinnedInfo->Format(true) : bHasPin ? FString(TEXT("This offer is no longer current.")) : FString(); }
    ERpgRestart Restart = ERpgRestart::Hidden;
    FString RestartError;
    FRpgRollCard Roll;
    FRpgShowFrame Presentation;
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
    void FinishRoll(uint64 Ticket, bool bVisibleSettle = false);
    TArray<FString> DescribePlaybackTrace() const;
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
    void PressVerb(int32 Verb, const FString& Selector = {});
    bool BrowsingTargets() const { return ArmedVerb != 0 && SpeechTarget.IsEmpty(); }
    void ChooseLine(const FRpgLineChoice& Choice);
    void OpenReply(const FString& Member);
    void SelectTarget(const FString& Member, const FString& ExpectedSelector = {});
    void FocusTarget(const FString& Member);
    void PinInspection();
    void PinTarget(const FString& Selector, const FString& Member);
    void CloseInspection();
    TFunction<void(const FRpgTarget&)> OnRestart;
    void AskRestart();
    void CancelRestart();
    void ConfirmRestart();
    void Retire(); // disconnect the presentation without sending Exit
    void Leave();
    bool WhoseTurn(FString& Out) const;
    void ReportStatus() const;
    void BeginDestroy() override;

private:
    struct FState;
    struct FAct;
    struct FViewFrame;
    struct FLayoutFrame;
    void RefreshLayout(const FLayoutFrame& Frame);
    void QueueFloor(const FString& Id, TArray<FIntPoint> Cells);
    void ReleaseFloor();
    friend class FOneRollRevealTest;
    friend class FInspectorRollTest;
    friend class FInspectorFloorTest;
    uint64 BeginRoll(const FString& Target);
    void AcceptStory(const rpgwire::Act& Event);
    void QueuePresentation(const rpgwire::Act& Event);
    void TickPresentation(float DeltaSeconds);
    void ReserveRelocation(const FJsonObject& Payload);
    bool ApplyRelocation(const FRpgShowStep& Step);
    void ApplyObservedStanding(const FString& Id);
    friend class FRpgFloorLandingsTest;
    void AcceptViewRead(const FString& Ahead, uint64 Boundary, FViewFrame Frame);
    void QueueView(uint64 Boundary, FViewFrame Frame);
    friend class FRpgPatrolLandingTest;
    void ShowObservation(const FString& Id);
    TSharedPtr<FState, ESPMode::ThreadSafe> State;
    UPROPERTY() TObjectPtr<ARpgBoard> Board;
    FDelegateHandle LandingSubscription;
    void DetachLanding();
    FStatus OnStatus;
    FReady OnReady;
    FLeft OnLeft;
    FString TurnMember;
    FString LastWords;
    TArray<FString> Record;
    TSharedPtr<TArray<FRpgStoryEntry>> History = MakeShared<TArray<FRpgStoryEntry>>();
    FString SpeechTarget, FocusMember, AttackSelector, WaitReason, RestartError;
    void SyncTargetRings(const FRpgPanelModel& Model);
    FRpgRestartPrompt RestartPrompt;
    void CheckRestart(const FString& Dungeon);
    void AddRecord(const FString& Line);
    FRpgPanelModel BuildPanel() const;
    TMap<FString, FString> DrawnSayMembers() const;
#if WITH_DEV_AUTOMATION_TESTS
    friend class FRpgMarchPresentationTest;
    friend class FRpgRelocationBoundaryTest;
    friend class FTwoSayTargetsTest;
    friend class FTargetRingsTest;
    friend class FRpgPanelAttackTest;
    friend class FPinnedInspectionTest;
    friend class FRpgPanelStandingTest;
    TFunction<void(const FAct&)> TestAct;
#endif
    TFunction<void()> OnFirstJoin;
    bool bJoining = false;
    bool bReady = false;
    bool bActing = false;
    int32 ArmedVerb = 0;
    void SetActingFromTurn();
    friend class FRpgShadowSightingTest;
    friend class FRpgShadowLayoutTest;
    friend class FRpgRejoinWhereTest;
    bool bLeaving = false;

    void AcceptBeat(const FString& Beat, const FString& Fields, const FString& Act);
    void AcceptRecord(const rpgwire::RecordBeat& Beat);
    void AcceptDeliveredStory(rpgwire::Act Event);
    void InstallOpening(rpgwire::SeatOpening Opening);
    void InvalidateSeat(const FString& Why);
    void ApplySight(const TArray<FString>& Gained, const TArray<FString>& Lost);
    void RefreshBoard();
    void RefreshView();
    void ApplyCachedWord(const FString& Member);
    void FailJoin(const FString& Why);
    void Act(FAct Request);
    bool CanAct(const TCHAR* Input) const;
    void PublishStatus();
};
