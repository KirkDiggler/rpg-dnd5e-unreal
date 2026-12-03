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
    friend class FRpgRejoinWhereTest;
    TSharedPtr<const FRpgManifest> Manifest;
    void PlaceFigure(const FString& Member, ERpgSide Side, const FIntPoint& Cell, const rpgwire::Member* Identity);
    AActor* SpawnNative(UClass* Class, const FVector& Location) const;
    TSet<FString> NativeFigures;
    UPROPERTY() TMap<FString, TObjectPtr<UClass>> NativeClasses;
    struct FMotion
    {
        FMotionStep Step;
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
    void BeginMotion(const FMotionStep& Step);
    void StopMotion(const FString& Member);
    void SetObservedCell(const FString& Member, const FIntPoint& Cell);
    void RelocateFigure(const FString& Member, const rpgwire::Relocation& Relocation, ERpgSide Side, const rpgwire::Member* Identity);
    // Local playback ordinals, never wire cursors. Advance only on a completed
    // seated player's transform. Callbacks run outside Playing iteration.
    uint64 WalkQueued = 0, WalkLanded = 0;
    struct FLanding { uint64 Step; TFunction<void()> Show; };
    TArray<FLanding> Landings;
    void AtLanding(uint64 Step, TFunction<void()> Show);
    TMap<FString, FIntPoint> Cells;
    FIntPoint StartCell = FIntPoint::ZeroValue;
    TArray<FIntPoint> KnownCells;
    FString Marked;
    TArray<FMotionStep> Waiting;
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
