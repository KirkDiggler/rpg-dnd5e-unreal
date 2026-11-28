#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "RpgPlay.generated.h"

RPGBOARD_API DECLARE_LOG_CATEGORY_EXTERN(LogRpgPlay, Log, All);

class ARpgBoard;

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
