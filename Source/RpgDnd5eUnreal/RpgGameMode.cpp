#include "RpgGameMode.h"
#include "RpgNextSeat.h"
#include "Engine/GameInstance.h"
#include "Kismet/GameplayStatics.h"

#include "Components/DirectionalLightComponent.h"
#include "Components/SkyLightComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/SkyLight.h"
#include "Engine/World.h"
#include "HAL/PlatformMisc.h"
#include "GameFramework/PlayerController.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/Paths.h"
#include "Misc/Parse.h"
#include "RpgBoard.h"
#include "RpgDnd5eUnreal.h"
#include "RpgHud.h"
#include "RpgLobbyModel.h"
#include "RpgPlay.h"
#include "RpgPlayerController.h"
#include "UnrealClient.h"
#if WITH_EDITOR
#include "Editor/UnrealEdEngine.h"
#include "UnrealEdGlobals.h"
#endif

namespace
{
    void TakeShot(UWorld* World, ARpgBoard* Board, const FString& Path, bool bShowUI = false)
    {
        if (!World || FApp::IsNullRHIRequested() || FPaths::IsRelative(Path)) return;
        APlayerController* Controller = World->GetFirstPlayerController();
        TArray<FRpgShotSubject> Subjects;
        if (IsValid(Board)) Board->ShotSubjects(Subjects);
        int32 Width = 0, Height = 0, FloorSamples = 0;
        if (Controller) Controller->GetViewportSize(Width, Height);
        TArray<FBox2D> Footprints;
        for (const FRpgShotSubject& Subject : Subjects)
        {
            FBox2D ScreenBox(ForceInit);
            bool Projected = Controller && Subject.Box.IsValid;
            for (int32 Corner = 0; Corner < 8 && Projected; ++Corner)
            {
                const FVector WorldPoint((Corner & 1) ? Subject.Box.Max.X : Subject.Box.Min.X,
                    (Corner & 2) ? Subject.Box.Max.Y : Subject.Box.Min.Y,
                    (Corner & 4) ? Subject.Box.Max.Z : Subject.Box.Min.Z);
                FVector2D Screen;
                if (!Controller->ProjectWorldLocationToScreen(WorldPoint, Screen)) Projected = false;
                else ScreenBox += Screen;
            }
            if (Projected && Subject.Point) ScreenBox = ScreenBox.ExpandBy(4.0);
            const int32 X0 = Projected ? FMath::FloorToInt(ScreenBox.Min.X) : -1;
            const int32 Y0 = Projected ? FMath::FloorToInt(ScreenBox.Min.Y) : -1;
            const int32 X1 = Projected ? FMath::CeilToInt(ScreenBox.Max.X) : -1;
            const int32 Y1 = Projected ? FMath::CeilToInt(ScreenBox.Max.Y) : -1;
            if (Subject.What.StartsWith(TEXT("cell-")))
            {
                if (!Projected || FloorSamples == 2 || X0 < 0 || Y0 < 0 || X1 >= Width || Y1 >= Height ||
                    Footprints.ContainsByPredicate([&](const FBox2D& Box) { return Box.Intersect(ScreenBox); })) continue;
                ++FloorSamples;
            }
            else if (!Subject.Point && Projected) Footprints.Add(ScreenBox);
            UE_LOG(LogRpgPlay, Display, TEXT("PIXEL %s %d %d %d %d %s"), *Subject.What, X0, Y0, X1, Y1, *Subject.Hex);
        }
        if (bShowUI && Controller)
            if (auto* Hud = Cast<ARpgHud>(Controller->GetHUD())) Hud->LogPanelRects();
        FScreenshotRequest::RequestScreenshot(Path, bShowUI, false);
        UE_LOG(LogRpgPlay, Display, TEXT("SHOT %s"), *Path);
    }
    FRpgDnd5eUnrealModule& GameModule()
    {
        return FModuleManager::GetModuleChecked<FRpgDnd5eUnrealModule>(TEXT("RpgDnd5eUnreal"));
    }
}

ARpgGameMode::ARpgGameMode()
{
    PlayerControllerClass = ARpgPlayerController::StaticClass();
    HUDClass = ARpgHud::StaticClass();
    DefaultPawnClass = nullptr;
    PrimaryActorTick.bCanEverTick = true;
}

void ARpgGameMode::StartPlay()
{
    Super::StartPlay();
    if (auto* Handoff = GetGameInstance()->GetSubsystem<URpgNextSeat>(); Handoff->Pending)
    {
        const FRpgTarget Fresh = Handoff->Pending.GetValue(); Handoff->Pending.Reset();
        Seat(Fresh); return;
    }
    FRpgTarget Target;
    FString Why;
    if (FRpgTarget::Parse(FCommandLine::Get(), Target, Why)) Seat(Target);
    else if (FParse::Param(FCommandLine::Get(), TEXT("RpgSession")) ||
        FString(FCommandLine::Get()).Contains(TEXT("-RpgSession=")) ||
        FString(FCommandLine::Get()).Contains(TEXT("-RpgMember=")))
    {
        SetStatus(Why);
        UE_LOG(LogRpgPlay, Display, TEXT("PLAY refused %s"), *Why);
    }
    else OpenLobby();
}

void ARpgGameMode::OpenLobby()
{
    const auto* PC = GetWorld()->GetFirstPlayerController();
    auto* Hud = PC ? Cast<ARpgHud>(PC->GetHUD()) : nullptr;
    if (!Hud) return;
    FRpgTarget Target;
    Target.Address = FPlatformMisc::GetEnvironmentVariable(TEXT("RPG_LOBBY_ADDR"));
    Target.Player = FPlatformMisc::GetEnvironmentVariable(TEXT("RPG_LOBBY_PLAYER"));
    Target.ShotOnJoin = FPlatformMisc::GetEnvironmentVariable(TEXT("RPG_LOBBY_PLAY_SHOT"));
    if (Target.Address.IsEmpty()) Target.Address = TEXT("127.0.0.1:50151");
    if (Target.Player.IsEmpty()) Target.Player = TEXT("player-alice");
    Lobby = URpgLobby::Create(this, MoveTemp(Target));
    const TWeakObjectPtr<ARpgGameMode> Weak(this);
    Lobby->OnLobby = [Weak](const FRpgLobbyModel& Model) {
        if (auto* Mode = Weak.Get())
            if (const auto* Controller = Mode->GetWorld()->GetFirstPlayerController())
                if (auto* CurrentHud = Cast<ARpgHud>(Controller->GetHUD())) CurrentHud->SetLobby(Mode->Lobby, Model);
    };
    Lobby->OnSeat = [Weak](const FRpgTarget& Seated) { if (auto* Mode = Weak.Get()) Mode->Seat(Seated); };
    if (auto* Controller = GetWorld()->GetFirstPlayerController())
    {
        Controller->bShowMouseCursor = true;
        FInputModeGameAndUI Input;
        Input.SetHideCursorDuringCapture(false);
        Controller->SetInputMode(Input);
    }
    UE_LOG(LogRpgPlay, Display, TEXT("LOBBY screen character"));
    GameModule().Ready(this);
    Lobby->RefreshCharacters();
}

void ARpgGameMode::Seat(const FRpgTarget& Target)
{
    if (Play) return;
    if (const auto* PC = GetWorld()->GetFirstPlayerController())
        if (auto* Hud = Cast<ARpgHud>(PC->GetHUD())) Hud->ClearLobby();

    UWorld* World = GetWorld();
    if (ADirectionalLight* Sun = World->SpawnActor<ADirectionalLight>(FVector(0.0, 0.0, 500.0), FRotator(-48.0, 32.0, 0.0)))
    {
        Sun->GetLightComponent()->SetIntensity(6.0f);
    }
    if (ASkyLight* Sky = World->SpawnActor<ASkyLight>(FVector(0.0, 0.0, 300.0), FRotator::ZeroRotator))
    {
        Sky->GetLightComponent()->SetIntensity(1.0f);
    }
    Board = World->SpawnActor<ARpgBoard>(FVector::ZeroVector, FRotator::ZeroRotator);
    const TWeakObjectPtr<ARpgGameMode> Weak(this);
    Play = URpgPlay::Create(this, Board,
        [Weak](const FString& Line) { if (ARpgGameMode* Mode = Weak.Get()) Mode->SetStatus(Line); },
        [Weak, LobbyShot = Lobby ? Target.ShotOnJoin : FString()](bool Ok, const FString& Detail)
        {
            ARpgGameMode* Mode = Weak.Get();
            if (!Mode) return;
            if (!Ok)
            {
                UE_LOG(LogRpgPlay, Display, TEXT("PLAY refused %s"), *Detail);
                return;
            }
            Mode->bReady = true;
            if (auto* Controller = Cast<ARpgPlayerController>(Mode->GetWorld()->GetFirstPlayerController()))
            {
                Controller->Adopt(Mode->Board, Mode->Play);
                Controller->ConsoleCommand(TEXT("ShowFlag.Tonemapper 0"));
            }
            if (!Mode->Lobby) GameModule().Ready(Mode);
            else if (!LobbyShot.IsEmpty()) TakeShot(Mode->GetWorld(), Mode->Board, LobbyShot);
        },
        [Weak] { if (ARpgGameMode* Mode = Weak.Get()) Mode->Left(); });
    Play->OnPanel = [Weak](const FRpgPanelModel& Model)
    {
        auto* Mode = Weak.Get();
        const auto* PC = Mode ? Mode->GetWorld()->GetFirstPlayerController() : nullptr;
        if (auto* Hud = PC ? Cast<ARpgHud>(PC->GetHUD()) : nullptr)
        {
            Hud->SetPlay(Mode->Play);
            Hud->SetPanel(Model);
        }
    };
    if (!Lobby && !Target.ShotOnJoin.IsEmpty())
    {
        Play->SetOnFirstJoin([Weak, Path = Target.ShotOnJoin]
        {
            if (ARpgGameMode* Mode = Weak.Get()) TakeShot(Mode->GetWorld(), Mode->Board, Path);
        });
    }
    Play->OnRestart = [Weak](const FRpgTarget& Fresh) {
        auto* Mode = Weak.Get(); if (!Mode || !Mode->bReady) return;
        Mode->GetGameInstance()->GetSubsystem<URpgNextSeat>()->Pending = Fresh;
        Mode->Play->Retire(); Mode->bReady = false;
        GameModule().NotReady(Mode);
        UGameplayStatics::OpenLevel(Mode,TEXT("/Engine/Maps/Entry"));
    };
    Play->Join(Target);
}

void ARpgGameMode::SetStatus(const FString& Line) const
{
    const APlayerController* Controller = GetWorld()->GetFirstPlayerController();
    if (auto* Hud = Controller ? Cast<ARpgHud>(Controller->GetHUD()) : nullptr) Hud->SetStatus(Line);
}

void ARpgGameMode::PostLogin(APlayerController* NewPlayer)
{
    Super::PostLogin(NewPlayer);
    if (auto* Controller = Cast<ARpgPlayerController>(NewPlayer); Controller && bReady) Controller->Adopt(Board, Play);
}

void ARpgGameMode::Left()
{
    GameModule().NotReady(this);
#if WITH_EDITOR
    if (GIsEditor && GUnrealEd)
    {
        GUnrealEd->RequestEndPlayMap();
        return;
    }
#endif
    FPlatformMisc::RequestExit(false);
}

void ARpgGameMode::EndPlay(const EEndPlayReason::Type Reason)
{
    if (Lobby) Lobby->Close();
    if (bReady || Lobby) GameModule().NotReady(this);
    bReady = false;
    Super::EndPlay(Reason);
}

void ARpgGameMode::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if (bReady || Lobby) GameModule().Pump(this);
}

void ARpgGameMode::Inject(const FString& Command, const TArray<FString>& Args)
{
    if (Command.StartsWith(TEXT("lobby-")) && Lobby && !Play)
    {
        InjectLobby(Command.Mid(6), Args);
        return;
    }
    if (!bReady || !Play || !Board) return;
    auto* Controller = Cast<ARpgPlayerController>(GetWorld()->GetFirstPlayerController());
    if (Command == TEXT("click") && Args.Num() == 2 && Controller)
    {
        FIntPoint Cell;
        if (LexTryParseString(Cell.X, *Args[0]) && LexTryParseString(Cell.Y, *Args[1])) Controller->ClickAtCell(Cell);
    }
    else if (Command == TEXT("click") && Args.Num() == 3 && Args[2] == TEXT("cell"))
    {
        FIntPoint Cell;
        if (LexTryParseString(Cell.X, *Args[0]) && LexTryParseString(Cell.Y, *Args[1])) Play->ClickCell(Cell);
    }
    else if (Command == TEXT("click") && Args.Num() == 1 && Board->CellOf(Args[0]))
    {
        Play->ClickFigure(Args[0]);
    }
    else if (Command == TEXT("level") && Args.Num() == 1 && Args[0].Len() == 1 && Args[0][0] >= 'A' && Args[0][0] <= 'D')
    {
        Play->SetLevel(Args[0][0] - 'A');
    }
    else if (Command == TEXT("key") && Args.Num() == 1 && Controller)
    {
        if (Args[0] == TEXT("Escape")) Controller->OnLeave();
        else if (Args[0] == TEXT("Q")) Controller->RotateInput(-1.f, 1.f);
        else if (Args[0] == TEXT("E")) Controller->RotateInput(1.f, 1.f);
    }
    else if (Command == TEXT("verb") && Args.Num() == 1)
    {
        if (Args[0] == TEXT("attack")) Play->PressVerb(1);
        else if (Args[0] == TEXT("end-turn")) Play->PressVerb(3);
        else if (Args[0] == TEXT("wait")) Play->PressVerb(URpgPlay::WaitVerb);
        else UE_LOG(LogRpgPlay, Display, TEXT("VERB unsupported %s"), *Args[0]);
    }
    else if (Command == TEXT("exit") && Args.IsEmpty())
    {
        Play->Leave();
    }
    else if (Command == TEXT("where") && Args.Num() == 1)
    {
        if (const FIntPoint* Cell = Board->CellOf(Args[0]))
            UE_LOG(LogRpgPlay, Display, TEXT("CELL %s %d %d"), *Args[0], Cell->X, Cell->Y);
    }
    else if (Command == TEXT("status") && Args.IsEmpty())
    {
        Play->ReportStatus();
    }
    else if (Command == TEXT("shot") && (Args.Num() == 1 || (Args.Num() == 2 && Args[1] == TEXT("ui"))) && !FApp::IsNullRHIRequested() && !FPaths::IsRelative(Args[0]))
    {
        TakeShot(GetWorld(), Board, Args[0], Args.Num() == 2);
    }
}

void ARpgGameMode::InjectLobby(const FString& Command, const TArray<FString>& Args)
{
    if (Command == TEXT("create"))
    {
        // The delayed scenario runs the same draft intents as the form.
        if (Args.IsEmpty()) Lobby->BeginCreate();
        else if (Args.Num() == 3 || Args.Num() == 4)
        {
            Lobby->SetDraftName(Args[0]);
            Lobby->SetDraftRace(Args[1]);
            Lobby->SetDraftClass(Args[2]);
            if (Args.Num() == 4) Lobby->SetDraftBackground(Args[3]);

        }
    }
    else if (Command == TEXT("choice") && Args.Num() == 3)
    {
        int32 Index;
        if (LexTryParseString(Index, *Args[1])) Lobby->SetDraftChoice(Args[0], Index, Args[2]);
    }
    else if (Command == TEXT("finalize") && Args.IsEmpty()) Lobby->FinalizeDraft();
    else if (Command == TEXT("play"))
    {
        if (Args.IsEmpty()) Lobby->PlayCharacter(Lobby->Model().LastFinalizedCharacter);
        else if (Args.Num() == 1) Lobby->PlayCharacter(Args[0]);
    }
    else if (Command == TEXT("resume") && Args.IsEmpty()) Lobby->Resume();
    else if (Command == TEXT("create-lobby") && Args.IsEmpty()) Lobby->CreateLobby();
    else if (Command == TEXT("ready") && Args.IsEmpty()) Lobby->SetReady(true);
    else if (Command == TEXT("dungeon") && Args.Num() == 1) Lobby->ChooseDungeon(Args[0]);
    else if (Command == TEXT("start") && Args.IsEmpty()) Lobby->Start();
    else if (Command == TEXT("shot") && Args.Num() == 1) TakeShot(GetWorld(), Board, Args[0], true);
    else if (Command == TEXT("exit") && Args.IsEmpty()) Left();
}
