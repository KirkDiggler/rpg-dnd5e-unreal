#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "RpgMotion.h"
#include "RpgBoard.generated.h"

class ACameraActor;
class FRpgManifest;
class FRpgCameraState;
namespace rpgwire { struct Member; struct Relocation; }
class UProceduralMeshComponent;

enum class ERpgSide : uint8 { Player, Npc, Monster };
struct FRpgWall { FString Id; FVector Centre; FVector Size; double Yaw = 0.0; bool Door = false; };
struct FRpgShotSubject { FString What; FBox Box; bool Point = false; FString Hex; };

// A presentation fact, not a record event: emitted only when a focused walk lands.
struct FRpgWalkLanding { FString Member; uint64 Boundary = 0; FIntPoint Cell = FIntPoint::ZeroValue; };
DECLARE_MULTICAST_DELEGATE_OneParam(FRpgWalkLandingDelegate, const FRpgWalkLanding&);
RPGBOARD_API ERpgSide SideOf(int Kind, bool HasClassRef, bool HasMonsterRef);
RPGBOARD_API bool ReadSighted(const FString& FieldsJson, const FString& Observer, TArray<FString>& OutGained, TArray<FString>& OutLost);
RPGBOARD_API FString StatusLine(const FString& WhoseTurn, bool TurnClock, const FString& LastWords);

UCLASS()
class RPGBOARD_API ARpgBoard final : public AActor
{
    GENERATED_BODY()

public:
    ARpgBoard();
    static constexpr double kWalkSeconds = 0.40;
    static constexpr double kSwingSeconds = 0.50;

    void SetManifest(const FRpgManifest& InManifest);
    void BuildFloor(const TArray<FIntPoint>& Cells, const FIntPoint& StartCell);
    void ShotSubjects(TArray<FRpgShotSubject>& Out) const;
    void QueueWalls(TArray<FRpgWall> Layout);
    void BuildGround();
    void SetFigureWord(const FString& Member, const FString& Word);
    void SetFigureDowned(const FString& Member, bool Downed);
    void PlaceFigure(const FString& Member, ERpgSide Side, const FIntPoint& Cell);
    void MoveMarkerTo(const FString& Whose);
    void Enqueue(const TArray<FMotionStep>& Steps);
    // Game thread. Remove the returned handle when the consumer or seat ends.
    FRpgWalkLandingDelegate& OnFocusWalkLanded() { return FocusWalkLanded; }
    const FIntPoint* CellOf(const FString& Member) const;
    bool FigureUnder(const FVector& Origin, const FVector& Direction, FString& Member) const;
    bool FloorUnder(const FVector& Origin, const FVector& Direction, FIntPoint& Cell) const;
    ACameraActor* Camera() const;
    void Clear();
    void ShadowFigure(const FString& Member);
    void ClearShadow(const FString& Member);
    bool HasShadow(const FString& Member) const;
    void SetFocus(const FString& Member);
    void SetActing(const FString& Member);
    FRpgCameraState& CameraState();
    void SetCameraLevel(int32 Level);
    void StepCameraLevel(int32 Direction);
    void OrbitCamera(float Yaw, float Pitch);
    void PanCamera(float Dx, float Dy);
    void ToggleCameraFollow();

    void Tick(float DeltaSeconds) override;

private:
    friend class URpgPlay;
    friend class FTargetRingsTest;
    friend class FWallRefreshPhaseTest;
    UPROPERTY() TMap<FString, TObjectPtr<AActor>> TargetRings;
    FString BrightTargetRing;
    void SetTargetRings(const TArray<FString>& Members, const FString& Bright);
    void PositionTargetRings();
    friend class FRpgNativeDownedTest;
    friend class FOneRollRevealTest;
    friend class FRpgPatrolLandingTest;
    friend class FRpgFloorLandingsTest;
    friend class FRpgMarchPresentationTest;
    friend class FRpgRelocationBoundaryTest;
    friend class FRpgWalkLandingTest;
    friend class FRpgRejoinWhereTest;
    TSharedPtr<const FRpgManifest> Manifest;
    void PlaceFigure(const FString& Member, ERpgSide Side, const FIntPoint& Cell, const rpgwire::Member* Identity);
    AActor* SpawnNative(UClass* Class, const FVector& Location) const;
    TSet<FString> NativeFigures;
    UPROPERTY() TMap<FString, TObjectPtr<UClass>> NativeClasses;
    struct FRelocationCut
    {
        FString Id;
        FVector2D From, To;
    };
    struct FQueuedMotion
    {
        FMotionStep Step;
        uint64 Boundary = 0;
        TOptional<FRelocationCut> Cut; // only the focused seat's authored cuts
    };
    struct FMotion
    {
        FMotionStep Step;
        uint64 Boundary = 0;
        FVector Start = FVector::ZeroVector;
        FVector End = FVector::ZeroVector;
        double Elapsed = 0.0;
    };
    void UpdateMarker();
    void ApplyColour(const FString& Member);
    void RefitCamera();
    void TickCamera(float DeltaSeconds);
    void ChangeCameraLevel(int32 Level);
    TSharedPtr<FRpgCameraState> Rig;
    FString FocusMember, ActingMember, AimMember;
    FVector Aim = FVector::ZeroVector, AimFrom = FVector::ZeroVector;
    float AimElapsed = 0.f;
    bool bHasAim = false, bFree = false, bManualLevel = false, bActingFocus = false;
    bool HasFigure(const FString& Member) const;
    void RemoveFigure(const FString& Member);
    void SetFigureSide(const FString& Member, ERpgSide Side);
    void BeginMotion(const FQueuedMotion& Queued);
    void StopMotion(const FString& Member);
    void SetObservedCell(const FString& Member, const FIntPoint& Cell);
    void QueueRelocation(const FString& Id, FVector2D From, FVector2D To);
    const FString* NextRelocationId() const;
    bool MatchesRelocation(const FString& Id, const rpgwire::Relocation& Relocation) const;
    bool TryRelocateFigure(const FString& Id, const FString& Member, const rpgwire::Relocation& Relocation, ERpgSide Side, const rpgwire::Member* Identity);
    // Local playback ordinals, never wire cursors. Reach a boundary only when
    // the focused figure actually takes its step or is set down by its story.
    uint64 QueuedBoundary = 0, ReachedBoundary = 0;
    struct FAtBoundary { uint64 Boundary; TFunction<void()> Show; };
    TArray<FAtBoundary> BoundaryCallbacks;
    void AtBoundary(uint64 Boundary, TFunction<void()> Show);
    void ReleaseBoundaries();
    TMap<FString, FIntPoint> Cells;
    FIntPoint StartCell = FIntPoint::ZeroValue;
    TArray<FIntPoint> KnownCells;
    FString Marked;
    FRpgWalkLandingDelegate FocusWalkLanded;
    uint64 PlaybackGeneration = 0; // Clear invalidates completed but undispatched markers.
    TArray<FQueuedMotion> Waiting;
    TMap<FString, FMotion> Playing;
    TFunction<void(float)> OnPresentationTick;
    UPROPERTY() TObjectPtr<UProceduralMeshComponent> Floor;
    UPROPERTY() TObjectPtr<ACameraActor> ViewCamera;
    UPROPERTY() TObjectPtr<AActor> Marker;
    TMap<FString, ERpgSide> Sides;
    TMap<FString, FString> Words;
    TMap<FString, bool> Downed;
    UPROPERTY() TMap<FString, TObjectPtr<AActor>> Shadows;
    TMap<FString, int32> ShadowStanding;
    FBox FloorBounds = FBox(ForceInit);
    TOptional<TArray<FRpgWall>> PendingWalls;
    void ApplyWalls(const TArray<FRpgWall>& Layout);
    UPROPERTY() TArray<TObjectPtr<AActor>> Walls;
    UPROPERTY() TObjectPtr<AActor> Ground;
    UPROPERTY() TMap<FString, TObjectPtr<AActor>> Figures;
};
