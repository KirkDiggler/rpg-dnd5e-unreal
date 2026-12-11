#include "RpgPlay.h"
#include "RpgRollReveal.h"
#include "RpgPlaybackTrace.h"
#include "RpgDescribe.h"
#include "RpgSayAdapter.h"

#include "Async/Async.h"
#include "Containers/StringConv.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "RpgManifest.h"
#include "RpgLobby.h"
#include "RpgLook.h"
#include "RpgBoard.h"
#include "RpgCameraState.h"
#include "RpgMotion.h"
#include "RpgRecordStream.h"
#include "RpgSession.h"

#include <memory>
#include <string>
#include <utility>
#include <vector>

DEFINE_LOG_CATEGORY(LogRpgPlay);

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Engine/World.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRpgTargetTest, "RpgBoard.Target.FourSwitchesParseAndAPartialOneIsRefused",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRpgTargetTest::RunTest(const FString& Parameters)
{
    FRpgTarget Target;
    FString Why;
    TestTrue(TEXT("all four switches parse"),
        FRpgTarget::Parse(TEXT("-RpgAddr=127.0.0.1:50151 -RpgSession=tomb -RpgMember=fighter -RpgPlayer=host"), Target, Why));
    TestEqual(TEXT("address"), Target.Address, FString(TEXT("127.0.0.1:50151")));
    TestEqual(TEXT("session"), Target.Session, FString(TEXT("tomb")));
    TestEqual(TEXT("member"), Target.Member, FString(TEXT("fighter")));
    TestEqual(TEXT("player"), Target.Player, FString(TEXT("host")));
    TestFalse(TEXT("two switches are not a target"), FRpgTarget::Parse(TEXT("-RpgAddr=x -RpgSession=y"), Target, Why));
    TestTrue(TEXT("refusal names the missing member"), Why.Contains(TEXT("RpgMember")));
    return !HasAnyErrors();
}
#endif

namespace
{
    constexpr int kAttack = 1;
    constexpr int kMove = 2;
    constexpr int kSpeak = 10;
    constexpr int kEndTurn = 3;

    FString Read(const std::string& Value) { return FString(UTF8_TO_TCHAR(Value.c_str())); }
    std::string Wire(const FString& Value) { return std::string(TCHAR_TO_UTF8(*Value)); }

    FString Row(const rpgwire::Afforded& Offered, int Verb)
    {
        const rpgwire::Declaration* Withheld = nullptr;
        for (const rpgwire::Declaration& Declaration : Offered.declarations)
        {
            if (Declaration.verb != Verb) continue;
            if (Declaration.available) return TEXT("available");
            if (!Withheld) Withheld = &Declaration;
        }
        return Withheld ? TEXT("withheld:") + Read(Withheld->why) : FString(TEXT("none"));
    }

    void ReportAfford(const rpgwire::Afforded& Offered)
    {
        UE_LOG(LogRpgPlay, Display, TEXT("AFFORD clock=%d attack=%s move=%s end-turn=%s"), Offered.clock,
            *Row(Offered, kAttack), *Row(Offered, kMove), *Row(Offered, kEndTurn));
    }

    using FRoster = TArray<TPair<FString, ERpgSide>>;

    const rpgwire::Member* FindIdentity(const std::vector<rpgwire::Member>& Members, const FString& Id)
    {
        const std::string Key = Wire(Id);
        for (const auto& Member : Members) if (Member.id == Key) return &Member;
        return nullptr;
    }

    FRoster ReadRoster(const std::vector<rpgwire::Member>& Members)
    {
        FRoster Roster;
        for (const rpgwire::Member& Member : Members)
        {
            Roster.Emplace(Read(Member.id), SideOf(static_cast<int>(Member.kind), !Member.class_ref.empty(), !Member.monster_ref.empty()));
        }
        return Roster;
    }

    void ReportRoster(const FRoster& Roster)
    {
        TArray<FString> Names;
        for (const auto& Member : Roster) Names.Add(Member.Key);
        UE_LOG(LogRpgPlay, Display, TEXT("ROSTER n=%d members=%s"), Names.Num(), *FString::Join(Names, TEXT(",")));
    }

    TArray<FIntPoint> ReadCells(const rpgwire::Atlas& Atlas)
    {
        TArray<FIntPoint> Cells;
        for (const rpgwire::Cell& Cell : Atlas.cells) Cells.Emplace(Cell.first, Cell.second);
        return Cells;
    }

    TArray<FRpgWall> ReadWalls(const rpgwire::Atlas& Atlas)
    {
        TArray<FRpgWall> Walls;
        for (const auto& Placed : Atlas.placed)
        {
            std::string Parent = Placed.id;
            const auto Cut = Parent.rfind("/span/");
            const bool Span = Cut != std::string::npos;
            if (Span) Parent.resize(Cut);
            auto Info = Atlas.authored.find(Parent);
            if (Info == Atlas.authored.end() && !Atlas.dungeon_key.empty()) Info = Atlas.authored.find(Atlas.dungeon_key + "/" + Parent);
            if (Info == Atlas.authored.end())
            {
                const auto Slash = Parent.rfind('/');
                Info = Atlas.authored.find(Slash == std::string::npos ? Parent : Parent.substr(Slash + 1));
            }
            if (Info == Atlas.authored.end()) continue;
            if (!Info->second.door && (Span != (Info->second.openings > 0))) continue;
            FRpgWall Wall;
            Wall.Id = Read(Placed.id);
            Wall.Centre = RpgLook::BoxCentre(Placed.origin_x, Placed.origin_y, Info->second.elevation, Info->second.height);
            Wall.Size = RpgLook::BoxSize(Placed.depth, Placed.width, Info->second.height);
            Wall.Yaw = Placed.facing;
            Wall.Door = Info->second.door;
            Walls.Add(MoveTemp(Wall));
        }
        return Walls;
    }
    void ReportFactions(const std::vector<rpgwire::Member>& Members)
    {
        TArray<FString> Values;
        for (const auto& Member : Members) if (!Member.faction.empty()) Values.Add(Read(Member.id) + TEXT(":") + Read(Member.faction));
        if (!Values.IsEmpty()) UE_LOG(LogRpgPlay, Display, TEXT("FACTIONS %s"), *FString::Join(Values, TEXT(",")));
    }
    FString CellText(const FIntPoint& Cell)
    {
        return FString::Printf(TEXT("(%d,%d)"), Cell.X, Cell.Y);
    }
}

struct URpgPlay::FLayoutFrame
{
    TArray<FIntPoint> Cells;
    FIntPoint Start;
    TArray<FRpgWall> Walls;
    int32 Placed;
};

struct URpgPlay::FViewFrame
{
    std::vector<rpgwire::Sighting> Rows;
};

struct URpgPlay::FState
{
    explicit FState(const FRpgTarget& Target)
        : Options{Wire(Target.Address), Wire(Target.Session), Wire(Target.Player), Wire(Target.Member)}
    {}

    rpgwire::RecordStream::Options Options;
    // Blocking RPCs and stream stop execute only on workers.
    TSharedPtr<rpgwire::Session, ESPMode::ThreadSafe> Session;
    TSharedPtr<rpgwire::RecordStream, ESPMode::ThreadSafe> Stream;
    TSharedPtr<rpgwire::StoryReader, ESPMode::ThreadSafe> Story;
    // These read models belong to the game thread after marshal.
    TOptional<FRpgInspectionSubject> Pinned;
    FRpgRollReveal Roll;
    FRpgShowPlayback Presentation;
    FRpgPlaybackTrace Trace;
    uint64 Footfalls = 0;
    TSet<FString> PresentationCovered, WithheldRelocation;
    TArray<FRpgStoryEntry> HeldHistory;
    rpgwire::Afforded Afforded_;
    rpgwire::RestartTicket Restart;
    std::vector<rpgwire::Member> Identities;
    TMap<FString, rpgwire::Sighting> Observed;
    TSet<FString> LostOnWire;
    TMap<FString, uint64> LossVersion, ShownVersion;
    uint64 NextViewVersion = 0;
    TOptional<uint64> SightBoundary;
    FString RecordCursor, AwaitRecord, StoryCursor;
    TOptional<TPair<FVector2D, FVector2D>> RelocationEnds; // contiguous record versions of one self relocation
    struct FFloorCut { FString Id; uint64 Boundary; FString Act; TOptional<FIntPoint> WalkTo; };
    struct FFloorBatch { FString Id; TArray<FIntPoint> Cells; };
    TArray<FFloorCut> FloorCuts; // only steps that can still affect presentation
    TArray<FFloorBatch> FloorAhead;
    TArray<FRpgWall> Walls;
    TMap<FString, TPair<FString, bool>> Words;
    TMap<FString, int32> Standing;
    bool bViewBusy = false;
    bool bViewPending = false;
    bool bReadRoster = false;
    bool bReadAtlas = false;
    bool bRefreshing = false;
    TArray<FIntPoint> KnownCells;
    FIntPoint Start = FIntPoint::ZeroValue;
};

struct URpgPlay::FAct
{
    int Verb = 0;
    FString Member;
    std::vector<rpgwire::Cell> Path;
    FString Arg;
    rpgwire::SpeechLine Speech;
    std::string Selector;
};

TMap<FString, FString> URpgPlay::DrawnSayMembers() const
{
    TMap<FString, FString> Drawn;
    if (!State || !IsValid(Board)) return Drawn;
    for (const auto& Row : State->Afforded_.declarations)
        if (Row.verb == kSpeak)
            for (const auto& Line : Row.lines)
            {
                const FString Member = Read(Line.member);
                if (!Board->HasFigure(Member) || Drawn.Contains(Member)) continue;
                const auto* Id = FindIdentity(State->Identities, Member);
                Drawn.Add(Member, Id && !Id->name.empty() ? Read(Id->name) : FString(TEXT("Someone")));
            }
    return Drawn;
}

bool FRpgTarget::Parse(const FString& CommandLine, FRpgTarget& Out, FString& Why)
{
    FRpgTarget Parsed;
    struct FSwitch { const TCHAR* Key; FString FRpgTarget::* Field; };
    for (const FSwitch& Switch : {FSwitch{TEXT("RpgAddr="), &FRpgTarget::Address},
        FSwitch{TEXT("RpgSession="), &FRpgTarget::Session}, FSwitch{TEXT("RpgMember="), &FRpgTarget::Member},
        FSwitch{TEXT("RpgPlayer="), &FRpgTarget::Player}})
    {
        FString& Field = Parsed.*Switch.Field;
        if (!FParse::Value(*CommandLine, Switch.Key, Field) || Field.IsEmpty())
        {
            Why = FString::Printf(TEXT("missing -%s"), Switch.Key);
            return false;
        }
    }
    FParse::Value(*CommandLine, TEXT("RpgShotOnJoin="), Parsed.ShotOnJoin);
    Out = MoveTemp(Parsed);
    Why.Reset();
    return true;
}

URpgPlay* URpgPlay::Create(UObject* Outer, ARpgBoard* InBoard, FStatus InStatus, FReady InReady, FLeft InLeft)
{
    URpgPlay* Play = NewObject<URpgPlay>(Outer);
    Play->Board = InBoard;
    static const FRpgManifest Manifest = FRpgManifest::Load(FPaths::ProjectConfigDir() / TEXT("RpgGameAssetsManifest.json"));
    if (IsValid(InBoard)) InBoard->SetManifest(Manifest);
    Play->OnStatus = MoveTemp(InStatus);
    Play->OnReady = MoveTemp(InReady);
    Play->OnLeft = MoveTemp(InLeft);
    if (IsValid(InBoard))
    {
        const TWeakObjectPtr<URpgPlay> Weak(Play);
        Play->LandingSubscription = InBoard->OnFocusWalkLanded().AddLambda([Weak](const FRpgWalkLanding& Landing) {
            auto* Owner = Weak.Get();
            if (!Owner || Owner->bLeaving || !Owner->State) return;
            Owner->State->Trace.Add({FString::Printf(TEXT("Footfall %llu"), ++Owner->State->Footfalls), Landing.Member,
                FString::Printf(TEXT("boundary %llu"), Landing.Boundary), CellText(Landing.Cell)});
        });
        InBoard->OnPresentationTick = [Weak](float DeltaSeconds) {
            if (auto* Owner = Weak.Get()) Owner->TickPresentation(DeltaSeconds);
        };
    }
    return Play;
}

void URpgPlay::DetachLanding()
{
    if (IsValid(Board)) Board->OnFocusWalkLanded().Remove(LandingSubscription);
    LandingSubscription.Reset();
}

void URpgPlay::SetOnFirstJoin(TFunction<void()> Callback) { OnFirstJoin = MoveTemp(Callback); }

void URpgPlay::Join(const FRpgTarget& Target)
{
    if (State) return;
    bJoining = true;
    TurnMember = Target.Member;
    State = MakeShared<FState, ESPMode::ThreadSafe>(Target);
    UE_LOG(LogRpgPlay, Display, TEXT("PLAY addr=%s session=%s member=%s"), *Target.Address, *Target.Session, *Target.Member);
    const TWeakObjectPtr<URpgPlay> Weak(this);
    const TSharedPtr<FState, ESPMode::ThreadSafe> Joining = State;
    Async(EAsyncExecution::ThreadPool, [Weak, Joining]
    {
        const auto& Options = Joining->Options;
        auto Session = MakeShared<rpgwire::Session, ESPMode::ThreadSafe>(rpgwire::Session::Options{Options.address, Options.player_id});
        rpgwire::SeatOpening Opening;
        std::string Error;
        if (!Session->OpenSeat(Options.session, Options.member, &Opening, &Error))
        {
            AsyncTask(ENamedThreads::GameThread, [Weak, Why = Read(Error)]
            {
                if (URpgPlay* Play = Weak.Get()) Play->FailJoin(Why);
            });
            return;
        }
        AsyncTask(ENamedThreads::GameThread, [Weak, Session = MoveTemp(Session), Opening = MoveTemp(Opening)]() mutable
        {
            URpgPlay* Play = Weak.Get();
            if (!Play || !Play->bJoining || !IsValid(Play->Board)) return;
            FState& Joined = *Play->State;
            Joined.Session = Session;
            const auto Invalidate = [Weak](const std::string& Reason)
            {
                AsyncTask(ENamedThreads::GameThread, [Weak, Why = Read(Reason)]
                {
                    if (URpgPlay* Owner = Weak.Get()) Owner->InvalidateSeat(Why);
                });
            };
            // Both streams resume AFTER the installed cuts. Their subscribe-then-
            // replay handoff still delivers everything written before subscription.
            auto Resume = Joined.Options;
            Resume.after_id = Opening.record_after;
            Joined.Stream = MakeShared<rpgwire::RecordStream, ESPMode::ThreadSafe>(MoveTemp(Resume),
                [Weak](const rpgwire::RecordBeat& Beat)
                {
                    AsyncTask(ENamedThreads::GameThread, [Weak, Beat]
                    {
                        if (URpgPlay* Owner = Weak.Get()) Owner->AcceptRecord(Beat);
                    });
                },
                [Invalidate](const rpgwire::StreamEnd& End) { Invalidate(End.message.empty() ? "Record stream ended" : End.message); });
            Joined.Story = MakeShared<rpgwire::StoryReader, ESPMode::ThreadSafe>(*Session,
                Joined.Options.session, Joined.Options.member, Opening.story_after,
                [Weak](const rpgwire::Act& Event)
                {
                    AsyncTask(ENamedThreads::GameThread, [Weak, Act = Event]() mutable
                    {
                        if (URpgPlay* Owner = Weak.Get(); Owner && Owner->bReady && !Owner->bLeaving)
                            Owner->AcceptDeliveredStory(MoveTemp(Act));
                    });
                }, Invalidate);
            const FString Dungeon = Read(Opening.atlas.dungeon_key);
            Play->InstallOpening(MoveTemp(Opening));
            if (Play->bReady) Play->CheckRestart(Dungeon);
        });
    });
}

void URpgPlay::CheckRestart(const FString& Dungeon)
{
    if (Dungeon.IsEmpty() || !OnRestart) return;
    const auto Options = State->Options;
    const TWeakObjectPtr<URpgPlay> Weak(this);
    Async(EAsyncExecution::ThreadPool, [Weak, Options, Key = Wire(Dungeon)] {
        rpgwire::Lobby Client({Options.address,Options.player_id});
        std::string Room, Run, Error;
        if (!Client.Active(Room,Run,Error) || Room.empty() || Run != Options.session || !Client.Solo(Room,Options.member,Error)) return;
        AsyncTask(ENamedThreads::GameThread,[Weak, Ticket=rpgwire::RestartTicket{Run,Options.member,Key,Room}] {
            if (auto* P = Weak.Get(); P && !P->bLeaving) { P->State->Restart = Ticket; P->RestartPrompt.Offer(); P->PublishStatus(); }
        });
    });
}
void URpgPlay::AskRestart()
{
    if (!CanAct(TEXT("restart"))) return;
    CancelSelection();
    RestartPrompt.Ask(); PublishStatus();
}
void URpgPlay::CancelRestart() { RestartPrompt.Cancel(); PublishStatus(); }
void URpgPlay::ConfirmRestart()
{
    if (bActing || bLeaving || !State || !OnRestart || !RestartPrompt.Begin()) return;
    RestartError.Reset(); PublishStatus();
    const auto Options = State->Options;
    const TWeakObjectPtr<URpgPlay> Weak(this);
    Async(EAsyncExecution::ThreadPool,[Weak, Options, Ticket=State->Restart]() mutable {
        rpgwire::Lobby Client({Options.address,Options.player_id});
        std::string Next, Error;
        const bool Ok = Client.Restart(Ticket,Next,Error);
        AsyncTask(ENamedThreads::GameThread,[Weak, Ticket=MoveTemp(Ticket), Ok, Next=Read(Next), Error=Read(Error), Options] {
            auto* P = Weak.Get(); if (!P || P->bLeaving) return;
            P->State->Restart = Ticket;
            if (!Ok) {
                P->RestartPrompt.Failed(Ticket.abandoned);
                P->RestartError = (Ticket.abandoned ? TEXT("Prior run ended. ") : TEXT("Restart not completed. ")) + Error;
                P->PublishStatus(); return;
            }
            UE_LOG(LogRpgPlay,Display,TEXT("RESTART from=%s to=%s"),*Read(Options.session),*Next);
            if (P->OnRestart) P->OnRestart({Read(Options.address),Next,Read(Options.member),Read(Options.player_id),{}});
        });
    });
}
void URpgPlay::Retire()
{
    if (bLeaving || !State) return;
    DetachLanding();
    State->Pinned.Reset();
    State->Presentation.Reset();
    State->PresentationCovered.Reset();
    State->WithheldRelocation.Reset();
    if (IsValid(Board)) Board->OnPresentationTick = {};
    if (IsValid(Board)) Board->SetTargetRings({}, {});
    bLeaving = true; bReady = bJoining = false;
    OnStatus = {}; OnPanel = {}; OnReady = {}; OnLeft = {};
    const auto Active = State;
    Async(EAsyncExecution::ThreadPool,[Active] {
        if (Active->Story) Active->Story->Stop();
        if (Active->Stream) Active->Stream->Stop();
    });
}

void URpgPlay::FailJoin(const FString& Why)
{
    if (!bJoining) return;
    bJoining = false;
    LastWords = Why;
    PublishStatus();
    if (OnReady) OnReady(false, Why);
}

void URpgPlay::InvalidateSeat(const FString& Why)
{
    if (bLeaving || (!bJoining && !bReady)) return;
    const FString Detail = Why + TEXT(" · reopen the run");
    bReady = false;
    ArmedVerb = 0;
    LastWords = Detail;
    State->Presentation.Reset();
    if (IsValid(Board))
    {
        Board->Clear();
        PublishStatus();
        if (OnPanel) OnPanel(BuildPanel());
    }
    auto Notify = MoveTemp(OnReady);
    Retire();
    if (Notify) Notify(false, Detail);
}

void URpgPlay::InstallOpening(rpgwire::SeatOpening Opening)
{
    if (!bJoining || !IsValid(Board)) return;
    const FString Seat = Read(State->Options.member);
    State->Identities = MoveTemp(Opening.roster);
    const auto* Identity = FindIdentity(State->Identities, Seat);
    if (!Opening.where || !Identity)
    {
        InvalidateSeat(TEXT("Snapshot has no placement or identity for this seat"));
        return;
    }
    State->RecordCursor = Read(Opening.record_after);
    State->Afforded_ = MoveTemp(Opening.offered);
    State->Start = FIntPoint(Opening.atlas.start.first, Opening.atlas.start.second);
    State->KnownCells = ReadCells(Opening.atlas);
    State->Walls = ReadWalls(Opening.atlas);
    ReportRoster(ReadRoster(State->Identities));
    ReportFactions(State->Identities);
    UE_LOG(LogRpgPlay, Display, TEXT("ATLAS cells=%d placed=%d"), State->KnownCells.Num(), static_cast<int32>(Opening.atlas.placed.size()));

    // The journals contribute history and turn controls only. Not even a
    // transient opening frame takes anyone's placement from a retained beat.
    for (const auto& Beat : Opening.record) AcceptBeat(Read(Beat.beat), Read(Beat.fields_json), Read(Beat.act));
    for (auto& Act : Opening.story)
    {
        Act.catch_up = true;
        AcceptDeliveredStory(MoveTemp(Act));
    }
    const FIntPoint At(Opening.where->first, Opening.where->second);
    Board->BuildFloor(State->KnownCells, State->Start);
    Board->QueueWalls(State->Walls);
    Board->BuildGround();
    Board->PlaceFigure(Seat, SideOf(static_cast<int>(Identity->kind), !Identity->class_ref.empty(), !Identity->monster_ref.empty()), At, Identity);
    if (!Board->HasFigure(Seat))
    {
        InvalidateSeat(TEXT("Could not place this seat"));
        return;
    }
    Board->Cells.Add(Seat, At);
    UE_LOG(LogRpgPlay, Display, TEXT("JOINED %s %d %d (snapshot)"), *Seat, At.X, At.Y);
    Board->SetFocus(Seat);
    // Seed other figures only from the coherent sight projection. Defer the
    // first-sighting notification until the controller has adopted the board.
    QueueView(Board->ReachedBoundary, {MoveTemp(Opening.view)});
    SetActingFromTurn();
    Board->MoveMarkerTo(TurnMember);
    bJoining = false;
    bReady = true;
    RefreshBoard(); // retry appearance for any sighting newer than a roster identity
    ReportAfford(State->Afforded_);
    PublishStatus();
    if (OnReady) OnReady(true, FString());
    if (OnFirstJoin && !bLeaving && Board->Figures.Num() > 1)
    {
        auto Callback = MoveTemp(OnFirstJoin); OnFirstJoin = nullptr; Callback();
    }
}

void URpgPlay::AcceptRecord(const rpgwire::RecordBeat& Beat)
{
    if (!bReady || bLeaving || !IsValid(Board)) return;
    using Item = rpgwire::RecordBeat::Item;
    if (Beat.item != Item::kEvent)
    {
        InvalidateSeat(Beat.item == Item::kRestarted ? TEXT("Record restarted") : TEXT("Record delivery interrupted"));
        return;
    }
    const FString Id = Read(Beat.id);
    if (Id <= State->RecordCursor) return;
    State->RecordCursor = Id;
    AcceptBeat(Read(Beat.beat), Read(Beat.fields_json), Read(Beat.act));
    if (!bLeaving && !State->AwaitRecord.IsEmpty() && Id >= State->AwaitRecord)
    {
        State->AwaitRecord.Reset();
        RefreshView();
    }
}

void URpgPlay::AcceptBeat(const FString& Beat, const FString& Fields, const FString& CausedBy)
{
    if (bLeaving || (!bJoining && !bReady) || !IsValid(Board)) return;
    UE_LOG(LogRpgPlay, Display, TEXT("BEAT %s act=%s"), *Beat, *CausedBy);
    FString Line = Beat, Member;
    TSharedPtr<FJsonObject> Payload;
    if (FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Fields), Payload) && Payload)
    {
        FString Words, Cause;
        if (Payload->TryGetStringField(TEXT("member"), Member)) Line += TEXT(" ") + Member;
        if (Payload->TryGetStringField(TEXT("words"), Words) || Payload->TryGetStringField(TEXT("text"), Words)) Line += TEXT(": ") + Words;
        if (Beat == TEXT("stayed") && Payload->TryGetStringField(TEXT("cause"), Cause) && Cause == TEXT("encounter:intent:wait"))
            UE_LOG(LogRpgPlay, Display, TEXT("STAY %s cause=%s"), *Member, *Cause);
        if (bReady && (Beat == TEXT("joined") || Beat == TEXT("exited")) && Member == Read(State->Options.member))
        {
            InvalidateSeat(TEXT("This seat changed"));
            return;
        }
    }
    AddRecord(Line);
    if (!bReady)
    {
        FString Next;
        if (Beat == TEXT("turn-ended") && Payload && Payload->TryGetStringField(TEXT("next"), Next) && !Next.IsEmpty())
            TurnMember = MoveTemp(Next);
        return;
    }
    if (Beat == TEXT("relocated") && Payload && Member == Read(State->Options.member))
        ReserveRelocation(*Payload);
    else State->RelocationEnds.Reset();
    // A place of admission is not a live movement or a sighting, even when
    // delivered after opening. An own seat change invalidates the whole view.
    if (Beat == TEXT("joined_at")) return;
    if (Beat == TEXT("sighted"))
    {
        TArray<FString> Gained, Lost;
        if (ReadSighted(Fields, Read(State->Options.member), Gained, Lost))
        {
            ApplySight(Gained, Lost);
        }
    }
    if (Beat == TEXT("cells_revealed"))
    {
        State->bReadAtlas = true;
        RefreshView();
    }

    TArray<FMotionStep> Steps;
    PlanMotion(Beat, Fields, Board->Cells, Steps);
    Steps.RemoveAll([this](const FMotionStep& Step)
    {
        return Step.kind != FMotionStep::Kind::Turn && (!Board->HasFigure(Step.member) || State->LostOnWire.Contains(Step.member));
    });
    for (const FMotionStep& Step : Steps)
    {
        switch (Step.kind)
        {
        case FMotionStep::Kind::Walk:
            UE_LOG(LogRpgPlay, Display, TEXT("MOTION walk %s %s→%s"), *Step.member, *CellText(Step.from), *CellText(Step.to));
            break;
        case FMotionStep::Kind::Swing:
            UE_LOG(LogRpgPlay, Display, TEXT("MOTION swing %s"), *Step.member);
            break;
        case FMotionStep::Kind::Turn:
            UE_LOG(LogRpgPlay, Display, TEXT("MOTION turn %s"), *Step.member);
            TurnMember = Step.member;
            SetActingFromTurn();
            PublishStatus();
            break;
        }
    }
    // A patrol beat may already be in the record while this observer is
    // still walking into (or out of) sight. A loss cancels that motion,
    // even if a later gain is delivered in the same burst.
    for (const auto& Step : Steps)
    {
        if (Step.kind != FMotionStep::Kind::Walk || Step.member == Read(State->Options.member))
        {
            Board->Enqueue({Step});
            if (Step.kind == FMotionStep::Kind::Walk)
                State->FloorCuts.Add({State->RecordCursor, Board->QueuedBoundary, CausedBy, Step.to});
            continue;
        }
        const TWeakObjectPtr<URpgPlay> Weak(this);
        Board->AtBoundary(Board->QueuedBoundary, [Weak, Step, Version = State->LossVersion.FindRef(Step.member)] {
            auto* Play = Weak.Get();
            if (Play && !Play->bLeaving && Play->Board->HasFigure(Step.member) &&
                Play->State->LossVersion.FindRef(Step.member) == Version && !Play->State->LostOnWire.Contains(Step.member))
                Play->Board->Enqueue({Step});
        });
    }
    ReleaseFloor();
    RefreshBoard();
    PublishStatus();
}

void URpgPlay::ApplySight(const TArray<FString>& Gained, const TArray<FString>& Lost)
{
    State->SightBoundary = Board->QueuedBoundary;
    for (const FString& Member : Lost)
    {
        ++State->LossVersion.FindOrAdd(Member);
        State->LostOnWire.Add(Member);
        Board->StopMotion(Member);
        const TWeakObjectPtr<URpgPlay> Weak(this);
        Board->AtBoundary(Board->QueuedBoundary, [Weak, Member] {
            auto* Play = Weak.Get();
            if (!Play || Play->bLeaving) return;
            if (auto* Seen = Play->State->Observed.Find(Member))
            {
                Seen->current_sight = false;
                Play->ShowObservation(Member);
            }
            else Play->Board->RemoveFigure(Member); // no observed place to remember
            UE_LOG(LogRpgPlay, Display, TEXT("LOST %s"), *Member);
        });
    }
    for (const FString& Member : Gained)
    {
        State->LostOnWire.Remove(Member);
        // A new sighting is the only later disclosure that can replace an
        // endpoint deliberately withheld by a relocation act.
        State->WithheldRelocation.Remove(Member);
        if (!FindIdentity(State->Identities, Member)) State->bReadRoster = true;
    }
    // A knowledge-only notification can withdraw placement without any regain.
    if (bReady) RefreshView();
}

void URpgPlay::RefreshBoard()
{
    const auto Active = State;
    if (!bReady || bLeaving || Active->bRefreshing || (!Active->bReadRoster && !Active->bReadAtlas)) return;
    const bool WantRoster = Active->bReadRoster;
    const bool WantAtlas = Active->bReadAtlas;
    Active->bReadRoster = Active->bReadAtlas = false;
    Active->bRefreshing = true;
    const TWeakObjectPtr<URpgPlay> Weak(this);
    Async(EAsyncExecution::ThreadPool, [Weak, Active, WantRoster, WantAtlas]
    {
        const auto& Options = Active->Options;
        std::vector<rpgwire::Member> Members;
        rpgwire::Atlas Atlas;
        std::string RosterError, AtlasError;
        const bool GotRoster = WantRoster && Active->Session->Roster(Options.session, Options.member, &Members, &RosterError);
        const bool GotAtlas = WantAtlas && Active->Session->Atlas(Options.session, Options.member, &Atlas, &AtlasError);
        AsyncTask(ENamedThreads::GameThread, [Weak, GotRoster, GotAtlas, Roster = ReadRoster(Members), Cells = ReadCells(Atlas),
            Start = FIntPoint(Atlas.start.first, Atlas.start.second), Placed = Atlas.placed.size(), Walls = ReadWalls(Atlas), Members = MoveTemp(Members),
            RosterWhy = Read(RosterError), AtlasWhy = Read(AtlasError)]() mutable
        {
            URpgPlay* Play = Weak.Get();
            if (!Play || Play->bLeaving || !IsValid(Play->Board)) return;
            if (GotRoster)
            {
                ReportRoster(Roster);
                ReportFactions(Members);
                Play->State->Identities = MoveTemp(Members);
                for (const auto& Member : Roster)
                    Play->ShowObservation(Member.Key); // only testimony already released to the board
                if (Play->ArmedVerb) Play->PublishStatus();
            }
            if (GotAtlas)
            {
                Play->RefreshLayout({MoveTemp(Cells), Start, MoveTemp(Walls), static_cast<int32>(Placed)});
            }
            if (!RosterWhy.IsEmpty() || !AtlasWhy.IsEmpty())
            {
                Play->LastWords = RosterWhy.IsEmpty() ? AtlasWhy : RosterWhy;
                Play->PublishStatus();
            }
            Play->State->bRefreshing = false;
            Play->RefreshBoard();
        });
    });
}

void URpgPlay::RefreshLayout(const FLayoutFrame& Frame)
{
    // The opening atlas seeds the floor. A refresh is a latest-state read,
    // never a source of new floor while this seat is playing its story.
    UE_LOG(LogRpgPlay, Display, TEXT("ATLAS cells=%d placed=%d"), Frame.Cells.Num(), Frame.Placed);
    Board->QueueWalls(Frame.Walls);
}

uint64 URpgPlay::BeginRoll(const FString& Target)
{
    const uint64 Ticket = State->Roll.Begin(Target);
    State->Trace.Add({FString::Printf(TEXT("Roll %llu"), Ticket), TEXT("Attack"), TEXT("waiting for reply"), {}});
    return Ticket;
}

TArray<FString> URpgPlay::DescribePlaybackTrace() const
{
    return State && !bLeaving ? State->Trace.Describe() : TArray<FString>{};
}

void URpgPlay::FinishRoll(uint64 Ticket, bool bVisibleSettle)
{
    if (bLeaving || !State || !State->Roll.End(Ticket)) return;
    const int32 Held = State->HeldHistory.Num();
    History->Append(MoveTemp(State->HeldHistory));
    const TCHAR* Marker = bVisibleSettle && State->Roll.Card.Result ? TEXT("die settled") : TEXT("no visible settle");
    State->Trace.Add({FString::Printf(TEXT("Roll %llu"), Ticket), {}, Marker, FString::Printf(TEXT("history +%d"), Held)});
    const FString Id = State->Roll.Target;
    if (State->Observed.Contains(Id)) { ApplyObservedStanding(Id); ShowObservation(Id); }
    PublishStatus();
}

void URpgPlay::AcceptDeliveredStory(rpgwire::Act Event)
{
    const FString Id = Read(Event.id);
    if (!Event.catch_up && Id > State->StoryCursor) State->StoryCursor = Id;
    if (!Event.catch_up && Event.floor && Event.floor->IsOwn(State->Options.member))
    {
        TArray<FIntPoint> Cells;
        for (const auto& Cell : Event.floor->cells) Cells.Emplace(Cell.first, Cell.second);
        QueueFloor(Id, MoveTemp(Cells));
    }
    const auto* Subject = FindIdentity(State->Identities, Read(Event.subject));
    const auto* Target = FindIdentity(State->Identities, Read(Event.target));
    Event.subject_name = Subject ? Subject->name : std::string{};
    Event.target_name = Target ? Target->name : std::string{};
    AcceptStory(Event);
    UE_LOG(LogRpgPlay, Display, TEXT("EVENTS act id=%s %s"), *Read(Event.id), *DescribeAct(Event, {}));
    if (bReady && OnPanel) OnPanel(BuildPanel());
}

void URpgPlay::AcceptStory(const rpgwire::Act& Event)
{
    // An ordered suffix, rather than hiding a strike but admitting the fall below it.
    const bool Held = State->Roll.Held();
    auto& Dest = Held ? State->HeldHistory : *History;
    const int32 Before = Dest.Num();
    AppendEvent(Dest, Event, Read(State->Options.member));
    using K = rpgwire::Act::Kind;
    if (Dest.Num() != Before && (Event.display == K::Attack || Event.display == K::Fall))
    {
        // A ticket names the gate, not the author of every act in the held suffix.
        // With no gate, do not guess a previous ticket.
        State->Trace.Add({Held ? FString::Printf(TEXT("Roll %llu"), State->Roll.Card.Ticket) : TEXT("Story"),
            Dest.Last().Kind + TEXT(" #") + Read(Event.id).Right(8),
            Held ? TEXT("received; held for die") : TEXT("on receipt"), Held ? TEXT("history waiting") : TEXT("history +1")});
    }
    QueuePresentation(Event);
}

void URpgPlay::QueuePresentation(const rpgwire::Act& Event)
{
    if (!State || !State->Presentation.Enqueue(Event)) return;
    if (Event.display == rpgwire::Act::Kind::FadeOut && !Event.subject.empty())
        State->PresentationCovered.Add(Read(Event.subject));
    TickPresentation(0.f);
}

void URpgPlay::ReserveRelocation(const FJsonObject& Payload)
{
    // The encounter writes the mover's BOTH first, then contiguous witness
    // versions of the same move. The Record stream includes all those versions;
    // another BOTH with the same endpoints in this run is not another cut.
    FString End;
    if (!Payload.TryGetStringField(TEXT("end"), End) || End != TEXT("both")) return;
    auto Position = [&Payload](const TCHAR* Field, FVector2D& At) {
        const TSharedPtr<FJsonObject>* Value = nullptr;
        return Payload.TryGetObjectField(Field, Value) && Value->IsValid()
            && (*Value)->TryGetNumberField(TEXT("x"), At.X) && (*Value)->TryGetNumberField(TEXT("y"), At.Y);
    };
    FVector2D From, To;
    if (!Position(TEXT("from"), From) || !Position(TEXT("to"), To)) return;
    if (State->RelocationEnds && State->RelocationEnds->Key == From && State->RelocationEnds->Value == To) return;
    State->RelocationEnds.Emplace(From, To);
    // Use the record only to order the boundary. Only the matching seat story
    // may supply the endpoints used for the presented transform.
    Board->QueueRelocation(State->RecordCursor, From, To);
    State->FloorCuts.Add({State->RecordCursor, Board->QueuedBoundary, {}, {}});
    State->SightBoundary = Board->QueuedBoundary;
    RefreshView();
}

bool URpgPlay::ApplyRelocation(const FRpgShowStep& Step)
{
    using End = rpgwire::Relocation::End;
    const FString& Member = Step.Member;
    const auto& Relocation = *Step.Relocation;
    const auto* Identity = FindIdentity(State->Identities, Member);
    const ERpgSide Side = Identity ? SideOf(static_cast<int>(Identity->kind), !Identity->class_ref.empty(), !Identity->monster_ref.empty()) : ERpgSide::Npc;
    if (!Board->TryRelocateFigure(Step.Id, Member, Relocation, Side, Identity)) return false;
    const bool Arrives = (Relocation.end == End::Both || Relocation.end == End::Arrived) && Relocation.to.has_value();
    if (!Arrives) State->WithheldRelocation.Add(Member);
    else State->WithheldRelocation.Remove(Member);
    return true;
}

void URpgPlay::TickPresentation(float DeltaSeconds)
{
    if (!State || !bReady || bLeaving || !IsValid(Board)) return;
    const FString Seat = Read(State->Options.member);
    const FString* NextCut = Board->NextRelocationId();
    // A story can be delayed, but once its ordered delivery passes a cut it
    // cannot fill that cut. Don't wait forever or show the raw record endpoint.
    if (NextCut && *NextCut < State->StoryCursor && !State->Presentation.HasRelocation(*NextCut, Seat))
    {
        InvalidateSeat(TEXT("Record relocation has no matching seat story"));
        return;
    }
    const FRpgShowFrame Before = State->Presentation.Frame();
    bool bUnmatchedCut = false;
    const TArray<FRpgShowStep> Finished = State->Presentation.Tick(DeltaSeconds, RpgLook::kShowFadeSeconds, RpgLook::kShowWordsSeconds,
        [this, &Seat, &bUnmatchedCut](const FRpgShowStep& Step) {
            if (Step.Member == Seat)
            {
                if (Step.Id > State->RecordCursor) return false;
                bUnmatchedCut = !Board->MatchesRelocation(Step.Id, *Step.Relocation);
                if (bUnmatchedCut) return false;
            }
            return ApplyRelocation(Step);
        });
    if (bUnmatchedCut)
    {
        InvalidateSeat(TEXT("Story relocation disagrees with its record cut"));
        return;
    }
    for (const FRpgShowStep& Step : Finished)
    {
        if (Step.Kind != ERpgShowStep::FadeIn || Step.Member.IsEmpty()) continue;
        State->PresentationCovered.Remove(Step.Member);
        if (!State->WithheldRelocation.Contains(Step.Member)) ShowObservation(Step.Member);
    }
    if (Before != State->Presentation.Frame() || !Finished.IsEmpty())
        if (OnPanel) OnPanel(BuildPanel());
}

void URpgPlay::QueueFloor(const FString& Id, TArray<FIntPoint> Cells)
{
    if (Id.IsEmpty() || Cells.IsEmpty()) return;
    State->Trace.Add({TEXT("Floor #") + Id.Right(8), FString::Printf(TEXT("received %d hexes"), Cells.Num()),
        Id > State->RecordCursor ? TEXT("waiting for record") : TEXT("record available"), {}});
    State->FloorAhead.Add({Id, MoveTemp(Cells)});
    ReleaseFloor();
}

void URpgPlay::ReleaseFloor()
{
    if (!bReady) return;
    // Act.id and RecordEvent.id share an ordered key space, not a counter.
    // Wait for the record to reach the observation, then use the last queued
    // own presentation boundary at or before it. No path length or timer.
    State->FloorCuts.RemoveAll([this](const auto& Cut) { return Cut.Boundary <= Board->ReachedBoundary; });
    int32 Count = 0;
    for (auto& Batch : State->FloorAhead)
    {
        if (Batch.Id > State->RecordCursor) break;
        uint64 At = Board->ReachedBoundary;
        const FState::FFloorCut* Pending = nullptr;
        for (const auto& Cut : State->FloorCuts)
        {
            if (Cut.Id > Batch.Id) break;
            At = Cut.Boundary; Pending = &Cut;
        }
        const FString Cue = TEXT("Floor #") + Batch.Id.Right(8);
        const FString Marker = !Pending ? (At ? TEXT("already landed") : TEXT("no pending step")) :
            Pending->WalkTo ? FString::Printf(TEXT("walk %s / landing %llu %s"), *Pending->Act.Right(8), At, *CellText(*Pending->WalkTo)) :
            FString::Printf(TEXT("relocation #%s / boundary %llu"), *Pending->Id.Right(8), At);
        if (Pending) State->Trace.Add({Cue, TEXT("waiting"), Marker, {}});
        Board->AtBoundary(At, [Weak = TWeakObjectPtr<URpgPlay>(this), Cue, Marker, Cells = MoveTemp(Batch.Cells)] {
            auto* Play = Weak.Get();
            if (!Play || Play->bLeaving) return;
            auto& Known = Play->State->KnownCells;
            const int32 Before = Known.Num();
            for (const auto& Cell : Cells) Known.AddUnique(Cell);
            const int32 New = Known.Num() - Before;
            if (New) Play->Board->BuildFloor(Known, Play->State->Start);
            Play->State->Trace.Add({Cue, {}, Marker, New ? FString::Printf(TEXT("board added %d"), New) : TEXT("already known; no draw")});
        });
        ++Count;
    }
    if (Count) State->FloorAhead.RemoveAt(0, Count);
}

void URpgPlay::ApplyCachedWord(const FString& Member)
{
    if (const auto* Word = State->Words.Find(Member))
    {
        Board->SetFigureWord(Member, Word->Key);
        if (State->Standing.Contains(Member)) Board->SetFigureDowned(Member, Word->Value);
    }
}
void URpgPlay::RefreshView()
{
    if (!bReady || bLeaving || !State || !State->Session) return;
    if (State->bViewBusy) { State->bViewPending = true; return; }
    State->bViewBusy = true;
    const auto Active = State;
    const TWeakObjectPtr<URpgPlay> Weak(this);
    const uint64 Boundary = Board->QueuedBoundary;
    const FString Cursor = Active->RecordCursor;
    Async(EAsyncExecution::ThreadPool, [Weak, Active, Boundary, Cursor]
    {
        std::vector<rpgwire::Sighting> Sightings;
        std::string Error;
        std::vector<rpgwire::RecordBeat> After;
        // A latest-only read cannot be projected onto an earlier footstep. If
        // the server has written past this cut, wait for delivery and read again.
        const bool Ok = Active->Session->View(Active->Options.session, Active->Options.member, &Sightings, &Error)
            && Active->Session->Record(Active->Options.session, Active->Options.member, Wire(Cursor), 1, &After, &Error);
        const FString Ahead = After.empty() ? FString() : Read(After.front().id);
        AsyncTask(ENamedThreads::GameThread, [Weak, Active, Ok, Ahead, Boundary, Sightings = MoveTemp(Sightings), Why = Read(Error)]() mutable
        {
            URpgPlay* Play = Weak.Get();
            if (!Play || Play->bLeaving || !IsValid(Play->Board)) return;
            if (Ok) Play->AcceptViewRead(Ahead, Boundary, {MoveTemp(Sightings)});
            else { Play->LastWords = Why; Play->PublishStatus(); }
            Active->bViewBusy = false;
            if (Active->bViewPending) { Active->bViewPending = false; Play->RefreshView(); }
        });
    });
}

bool URpgPlay::CanAct(const TCHAR* Input) const
{
    if (bReady && !bActing && !bLeaving && !RestartPrompt.BlocksPlay()) return true;
    UE_LOG(LogRpgPlay, Display, TEXT("DROP %s"), Input);
    return false;
}

void URpgPlay::ClickCell(const FIntPoint& Cell)
{
    if (!CanAct(TEXT("click"))) return;
    if (ArmedVerb == kAttack || ArmedVerb == kSpeak) return;
    CancelSelection();
    const FIntPoint* Here = Board->CellOf(Read(State->Options.member));
    if (!Here || *Here == Cell)
    {
        UE_LOG(LogRpgPlay, Display, TEXT("DROP click %s"), Here ? TEXT("same-cell") : TEXT("no member cell"));
        return;
    }
    FAct Request;
    Request.Verb = kMove;
    Request.Arg = FString::Printf(TEXT("%s…%s"), *CellText(*Here), *CellText(Cell));
    const TArray<FIntPoint> Line = HexLine(*Here, Cell);
    for (int32 Index = 1; Index < Line.Num(); ++Index) Request.Path.emplace_back(Line[Index].X, Line[Index].Y);
    Act(MoveTemp(Request));
}

void URpgPlay::ClickFigure(const FString& Member)
{
    if (!CanAct(TEXT("click"))) return;
    if (ArmedVerb == kSpeak)
    {
        SelectTarget(Member);
        return;
    }
    FAct Request;
    if (ArmedVerb == kAttack)
    {
        const auto Model = BuildPanel();
        if (!Model.TargetRows.ContainsByPredicate([&](const auto& Row){ return Row.Member == Member && Row.bAvailable; })) return;
        Request.Selector = Wire(AttackSelector);
    }
    CancelSelection();
    Request.Verb = kAttack;
    Request.Member = Member;
    Request.Arg = Member;
    Act(MoveTemp(Request));
}

void URpgPlay::SetLevel(int32 Level) { if (IsValid(Board)) Board->SetCameraLevel(Level); }
void URpgPlay::WheelStep(float Value, bool bOverPanel)
{
    if (bOverPanel || Value == 0.f) return;
    StepLevel(FMath::Sign(Value));
}

void URpgPlay::StepLevel(int32 Direction) { if (IsValid(Board)) Board->StepCameraLevel(Direction); }
void URpgPlay::Pan(float Dx, float Dy) { if (IsValid(Board)) Board->PanCamera(Dx, Dy); }
void URpgPlay::ToggleFollow() { if (IsValid(Board)) Board->ToggleCameraFollow(); }

void URpgPlay::Rotate(float Degrees)
{
    if (!IsValid(Board) || Degrees == 0.f) return;
    Board->OrbitCamera(Degrees, 0.f);
    UE_LOG(LogRpgPlay, Display, TEXT("CAM rotate yaw=%.2f"), Board->CameraState().Yaw);
}

void URpgPlay::Orbit(float Yaw, float Pitch)
{
    if (!IsValid(Board) || (Yaw == 0.f && Pitch == 0.f)) return;
    Board->OrbitCamera(Yaw, Pitch);
    const auto& Camera = Board->CameraState();
    UE_LOG(LogRpgPlay, Display, TEXT("CAM orbit yaw=%.2f pitch=%.2f"), Camera.Yaw, Camera.CurrentPitch);
}

void URpgPlay::SetActingFromTurn()
{
    FString Member;
    WhoseTurn(Member);
    Board->SetActing(Member);
}

void URpgPlay::CancelSelection()
{
    const bool bArmed = ArmedVerb != 0;
    ArmedVerb = 0; SpeechTarget.Reset(); FocusMember.Reset(); AttackSelector.Reset();
    if (bArmed) { LastWords.Reset(); PublishStatus(); }
}

void URpgPlay::SelectTarget(const FString& Member, const FString& ExpectedSelector)
{
    if (ExpectedSelector != AttackSelector) return;
    if (ArmedVerb == kAttack) { ClickFigure(Member); return; }
    if (ArmedVerb != kSpeak || !CanAct(TEXT("select speaker"))) return;
    const auto Model = BuildPanel();
    const auto* Row = Model.TargetRows.FindByPredicate([&](const auto& Target){ return Target.Member == Member; });
    if (!Row) return;
    SpeechTarget = Member;
    FocusMember.Reset();
    LastWords = TEXT("Speaking to ") + Row->Label + TEXT(" · choose a line");
    PublishStatus();
}

void URpgPlay::FocusTarget(const FString& Member)
{
    if (!BrowsingTargets() || FocusMember == Member || bLeaving || !IsValid(Board)) return;
    FocusMember = Member;
    const auto Model = BuildPanel();
    SyncTargetRings(Model);
    if (OnPanel) OnPanel(Model); // content changes, not the row under the pointer
}

void URpgPlay::PinInspection()
{
    PinTarget(AttackSelector,FocusMember);
}
void URpgPlay::PinTarget(const FString& Selector, const FString& Member)
{
    if (!State || ArmedVerb != kAttack || Selector.IsEmpty() || AttackSelector != Selector) return;
    if (!BuildPanel().TargetRows.ContainsByPredicate([&](const auto& row){ return row.Member == Member; })) return;
    State->Pinned = FRpgInspectionSubject{Selector,Member};
    if (OnPanel) OnPanel(BuildPanel());
}
void URpgPlay::CloseInspection()
{
    if (!State || !State->Pinned) return;
    State->Pinned.Reset();
    if (OnPanel) OnPanel(BuildPanel());
}

void URpgPlay::SyncTargetRings(const FRpgPanelModel& Model)
{
    if (!IsValid(Board)) return;
    TArray<FString> Members;
    for (const auto& Row : Model.TargetRows)
        if (Row.bAvailable || Row.Member == FocusMember) Members.Add(Row.Member);
    if (!Members.Contains(FocusMember)) FocusMember.Reset();
    Board->SetTargetRings(Members, Model.SelectedSpeaker.IsEmpty() ? FocusMember : Model.SelectedSpeaker);
}

void URpgPlay::OpenReply(const FString& Member)
{
    if (!CanAct(TEXT("reply")) || !BuildPanel().ReplyMembers.Contains(Member)) return;
    PressVerb(kSpeak);
    SelectTarget(Member);
}
void URpgPlay::ChooseLine(const FRpgLineChoice& Choice)
{
    if (!CanAct(TEXT("say")) || ArmedVerb != kSpeak || !State || !IsValid(Board)) return;
    const auto Intent = FRpgSayAdapter::Choose(State->Afforded_, DrawnSayMembers(), SpeechTarget, Choice);
    if (!Intent) return; // revalidate against the current offer and displayed figures
    FAct Request; Request.Verb = kSpeak; Request.Arg = Choice.Member + TEXT(" ") + Choice.Id;
    Request.Speech = *Intent;
    CancelSelection();
    Act(MoveTemp(Request));
}
void URpgPlay::CancelOrLeave()
{
    if (RestartPrompt.BlocksPlay()) { CancelRestart(); return; }
    if (State && State->Pinned) { CloseInspection(); return; }
    if (ArmedVerb) CancelSelection(); else Leave();
}

void URpgPlay::PressVerb(int32 Verb, const FString& Selector)
{
    if (!CanAct(TEXT("verb"))) return;
    const auto Panel = BuildPanel();
    const auto* Button = Panel.Verbs.FindByPredicate([&](const auto& Row) { return Row.Verb == Verb && Row.bEnabled && (Selector.IsEmpty() || Selector == Row.Selector); });
    if (!Button) return;
    if (ArmedVerb) CancelSelection();
    if (Verb == kEndTurn) EndTurn();
    else if (Verb == WaitVerb) Wait();
    else if (Verb == kAttack || Verb == kSpeak)
    {
        SpeechTarget.Reset(); ArmedVerb = Verb;
        if (Verb == kSpeak) { LastWords = TEXT("Say · choose a ringed figure or a name"); PublishStatus(); }
        if (Verb == kAttack) { AttackSelector = Button->Selector; LastWords = TEXT("Attack · inspect a target, click to swing"); PublishStatus(); UE_LOG(LogRpgPlay, Display, TEXT("ARM attack")); }
    }
}

void URpgPlay::Wait()
{
    if (!CanAct(TEXT("wait"))) return;
    FAct Request;
    Request.Verb = WaitVerb;
    Act(MoveTemp(Request));
}

void URpgPlay::EndTurn()
{
    if (!CanAct(TEXT("end-turn"))) return;
    FAct Request;
    Request.Verb = kEndTurn;
    Act(MoveTemp(Request));
}

void URpgPlay::Act(FAct Request)
{
#if WITH_DEV_AUTOMATION_TESTS
    if (TestAct) { TestAct(Request); return; }
#endif
    if (Request.Verb == kAttack && State->Roll.Held()) return;
    const uint64 Ticket = Request.Verb == kAttack ? BeginRoll(Request.Member) : 0;
    bActing = true;
    const TCHAR* Verb = Request.Verb == kAttack ? TEXT("attack") : Request.Verb == kMove ? TEXT("move") : Request.Verb == kSpeak ? TEXT("speak") : Request.Verb == WaitVerb ? TEXT("wait") : TEXT("end-turn");
    const FString Actor = Read(State->Options.member);
    UE_LOG(LogRpgPlay, Display, TEXT("VERB %s %s%s"), Verb, *Actor,
        *(Request.Arg.IsEmpty() ? FString() : TEXT(" ") + Request.Arg));
    const auto Declaration = Request.Selector.empty() ? rpgwire::DeclarationFor(State->Afforded_, Request.Verb) : Request.Selector;
    const TWeakObjectPtr<URpgPlay> Weak(this);
    const TSharedPtr<FState, ESPMode::ThreadSafe> Active = State;
    Async(EAsyncExecution::ThreadPool, [Weak, Active, Request = MoveTemp(Request), Declaration, Verb, Ticket]
    {
        const auto& Options = Active->Options;
        auto& Session = *Active->Session;
        std::string Error;
        std::string Words;
        TOptional<FRpgRollResult> Result;
        bool Ok;
        if (Request.Verb == kMove)
        {
            rpgwire::Walk Walk;
            Ok = Session.Move(Options.session, Options.member, Request.Path, Declaration, &Walk, &Error);
            if (Ok && !Walk.continues) Words = Walk.stop_reason;
        }
        else if (Request.Verb == kAttack)
        {
            rpgwire::Swing Swing;
            Ok = Session.Attack(Options.session, Options.member, Wire(Request.Member), Declaration, &Swing, &Error);
            if (Ok && !Swing.paused && !Swing.warded)
            {
                auto& Value = Result.Emplace(); Value.Check.Faces.Add(Swing.roll);
                Value.Check.Total = Swing.total; Value.Check.Against = Swing.against;
                Value.Verdict = Swing.critical ? TEXT("Critical hit") : Swing.hit ? TEXT("Hit") : TEXT("Miss");
            }
        }
        else if (Request.Verb == kSpeak)
        {
            Ok = Session.Speak(Options.session, Options.member, Request.Speech, &Error);
        }
        else if (Request.Verb == WaitVerb)
        {
            Ok = Session.Wait(Options.session, Options.member, &Error);
        }
        else
        {
            std::string Next;
            bool Wrapped = false;
            Ok = Session.EndTurn(Options.session, Options.member, Declaration, &Next, &Wrapped, &Error);
        }
        if (!Ok) Words = Error;
        const bool bWait = Request.Verb == WaitVerb;
        rpgwire::Afforded Offered;
        std::string AffordError;
        const bool Refreshed = Session.Afford(Options.session, Options.member, &Offered, &AffordError);
        AsyncTask(ENamedThreads::GameThread, [Weak, Verb, Ok, bWait, Refreshed, Ticket, Result = MoveTemp(Result), Offered = MoveTemp(Offered),
            Last = Read(Words), RefreshWhy = Read(AffordError)]
        {
            URpgPlay* Play = Weak.Get();
            if (!Play || Play->bLeaving) return;
            if (Ticket)
            {
                if (Result && Play->State->Roll.Held() && Play->State->Roll.Card.Ticket == Ticket)
                    Play->State->Trace.Add({FString::Printf(TEXT("Roll %llu"), Ticket), TEXT("attack result received"), {},
                        Play->OnPanel ? TEXT("die ready") : TEXT("no HUD")});
                if (!Result || !Play->OnPanel) Play->FinishRoll(Ticket);
                else Play->State->Roll.Ready(Ticket, *Result);
            }
            if (!Ok)
            {
                UE_LOG(LogRpgPlay, Display, TEXT("REFUSED %s %s"), Verb, *Last);
                Play->AddRecord(Last);
            }
            if (bWait) Play->WaitReason = Ok ? FString() : Last;
            if (Refreshed)
            {
                Play->State->Afforded_ = Offered;
                ReportAfford(Offered);
            }
            Play->LastWords = (!Refreshed && Last.IsEmpty()) ? RefreshWhy : Last;
            Play->bActing = false;
            Play->PublishStatus();
            Play->RefreshView();
        });
    });
}

void URpgPlay::Leave()
{
    if (!CanAct(TEXT("exit"))) return;
    DetachLanding();
    bLeaving = true;
    State->Presentation.Reset();
    State->PresentationCovered.Reset();
    State->WithheldRelocation.Reset();
    if (IsValid(Board)) Board->OnPresentationTick = {};
    const auto Active = State;
    const TWeakObjectPtr<URpgPlay> Weak(this);
    UE_LOG(LogRpgPlay, Display, TEXT("VERB exit %s"), *Read(Active->Options.member));
    Async(EAsyncExecution::ThreadPool, [Weak, Active]
    {
        const auto& Options = Active->Options;
        std::string Error;
        if (Active->Story) Active->Story->Stop();
        const bool Ok = Active->Session->Exit(Options.session, Options.member, &Error);
        Active->Stream->Stop();
        AsyncTask(ENamedThreads::GameThread, [Weak, Ok, Why = Read(Error)]
        {
            URpgPlay* Play = Weak.Get();
            if (!Play) return;
            if (!Ok)
            {
                UE_LOG(LogRpgPlay, Display, TEXT("REFUSED exit %s"), *Why);
                Play->LastWords = Why;
                Play->PublishStatus();
            }
            if (IsValid(Play->Board)) Play->Board->Clear();
            UE_LOG(LogRpgPlay, Display, TEXT("EXIT"));
            if (Play->OnLeft) Play->OnLeft();
        });
    });
}

bool URpgPlay::WhoseTurn(FString& Out) const
{
    Out = TurnMember;
    return !Out.IsEmpty();
}

void URpgPlay::ReportStatus() const
{
    UE_LOG(LogRpgPlay, Display, TEXT("STATUS %s"), *StatusLine(TurnMember, State && State->Afforded_.clock == 2, LastWords));
}

void URpgPlay::PublishStatus()
{
    const auto Model = BuildPanel();
    if (ArmedVerb == kSpeak && !SpeechTarget.IsEmpty() && Model.SelectedSpeaker.IsEmpty())
    {
        SpeechTarget.Reset();
        LastWords = TEXT("Speaker no longer offered · choose another");
    }
    SyncTargetRings(Model);
    ReportStatus();
    if (OnStatus) OnStatus(StatusLine(TurnMember, State && State->Afforded_.clock == 2, LastWords));
    if (OnPanel && State && bReady) OnPanel(Model);
}

void URpgPlay::BeginDestroy()
{
    DetachLanding();
    if (IsValid(Board)) Board->OnPresentationTick = {};
    if (State) { State->Presentation.Reset(); State->PresentationCovered.Reset(); State->WithheldRelocation.Reset(); }
    if (!bLeaving && State && (State->Story || State->Stream))
    {
        Async(EAsyncExecution::ThreadPool, [Active = State] {
            if (Active->Story) Active->Story->Stop();
            if (Active->Stream) Active->Stream->Stop();
        });
    }
    Super::BeginDestroy();
}

void URpgPlay::AcceptViewRead(const FString& Ahead, uint64 Boundary, FViewFrame Frame)
{
    if (Ahead.IsEmpty())
    {
        if (!State->bViewPending) QueueView(Boundary, MoveTemp(Frame));
        return;
    }
    if (State->RecordCursor < Ahead)
    {
        State->AwaitRecord = Ahead;
        State->bViewPending = false;
    }
    else State->bViewPending = true; // the stream caught up while the read was returning
}

void URpgPlay::QueueView(uint64 Boundary, FViewFrame Frame)
{
    const TWeakObjectPtr<URpgPlay> Weak(this);
    // Held testimony or an explicit withdrawal belongs to the last observation invalidation
    // covered by this read, not to unrelated later walking. A latest-only
    // view cannot disambiguate two unsampled knowledge changes.
    const uint64 MemoryAt = FMath::Min(Boundary, State->SightBoundary.Get(Boundary));
    State->SightBoundary.Reset();
    const uint64 Version = ++State->NextViewVersion;
    int32 Count = 0;
    bool NeedIdentity = false;
    for (auto& Row : Frame.Rows)
    {
        const FString Id = Read(Row.id);
        if (Id == Read(State->Options.member)) continue;
        if (!Row.stance.empty()) ++Count;
        // Sight may have changed between the opening roster and starting the
        // reader. Fetch appearance, but never take placement from a roster.
        NeedIdentity |= Row.has_position && !State->Observed.Contains(Id) && !FindIdentity(State->Identities, Id);
        const uint64 ShowAt = Row.current_sight && Row.has_position ? Boundary : MemoryAt;
        Board->AtBoundary(ShowAt, [Weak, Id, Seen = MoveTemp(Row), Version] {
            auto* Play = Weak.Get();
            if (!Play || Play->bLeaving || Play->State->ShownVersion.FindRef(Id) > Version) return;
            Play->State->ShownVersion.Add(Id, Version);
            Play->State->Observed.Add(Id, Seen);
            Play->ApplyObservedStanding(Id);
            Play->ShowObservation(Id);
        });
    }
    if (NeedIdentity && State->Session) { State->bReadRoster = true; RefreshBoard(); }
    UE_LOG(LogRpgPlay, Display, TEXT("VIEW sightings=%d words=%d"), static_cast<int32>(Frame.Rows.size()), Count);
    Board->AtBoundary(Boundary, [Weak] { if (auto* Play = Weak.Get(); Play && !Play->bLeaving) Play->PublishStatus(); });
}

void URpgPlay::ApplyObservedStanding(const FString& Id)
{
    const auto& Seen = State->Observed.FindChecked(Id);
    const bool DelayFall = Seen.standing == 2 && State->Roll.Held() && Id == State->Roll.Target;
    if (!Seen.has_position || !Seen.standing) State->Standing.Remove(Id);
    else if (!DelayFall) State->Standing.Add(Id, Seen.standing);
    State->Words.Add(Id, {Read(Seen.stance), State->Standing.FindRef(Id) == 2});
}

void URpgPlay::ShowObservation(const FString& Id)
{
    if (State->PresentationCovered.Contains(Id) || State->WithheldRelocation.Contains(Id)) return;
    const auto* Seen = State->Observed.Find(Id);
    if (!Seen) return; // roster alone is neither a gain nor a withdrawal
    if (!Seen->has_position)
    {
        Board->ClearShadow(Id);
        if (Board->HasFigure(Id)) Board->RemoveFigure(Id);
        return;
    }
    const FIntPoint At(Seen->cell.first, Seen->cell.second);
    if (!Seen->current_sight && Board->HasShadow(Id))
    {
        const auto Ghost = Board->Shadows.FindRef(Id);
        if (FVector2D(Ghost->GetActorLocation()).Equals(CentreOf(At), 0.01) &&
            (!State->Standing.Contains(Id) || Board->ShadowStanding.FindRef(Id) == State->Standing.FindRef(Id))) return;
    }
    const bool NewLive = !Board->HasFigure(Id);
    if (NewLive)
    {
        const auto* Identity = FindIdentity(State->Identities, Id);
        if (!Identity) return; // the roster callback retries the released observation
        Board->PlaceFigure(Id, SideOf(static_cast<int>(Identity->kind), !Identity->class_ref.empty(), !Identity->monster_ref.empty()), At, Identity);
        if (Board->HasFigure(Id)) Board->Cells.Add(Id, At);
    }
    ApplyCachedWord(Id);
    if (!Seen->current_sight)
    {
        Board->SetObservedCell(Id, At);
        Board->ShadowFigure(Id);
        UE_LOG(LogRpgPlay, Display, TEXT("MEMORY %s %s"), *Id, *CellText(At));
    }
    else if (NewLive && Board->HasFigure(Id))
    {
        UE_LOG(LogRpgPlay, Display, TEXT("SIGHT observer=%s gained=%s"), *Read(State->Options.member), *Id);
        UE_LOG(LogRpgPlay, Display, TEXT("JOINED %s %d %d"), *Id, At.X, At.Y);
        if (OnFirstJoin && !bJoining) { auto Callback = MoveTemp(OnFirstJoin); OnFirstJoin = nullptr; Callback(); }
    }
}

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRpgRejoinWhereTest, "RpgBoard.Join.RejoinPlacesSeatAtCurrentWhere", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRpgRejoinWhereTest::RunTest(const FString&)
{
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
    auto* Board = World->SpawnActor<ARpgBoard>();
    auto* Play = URpgPlay::Create(Board, Board, {}, {}, {});
    Play->State = MakeShared<URpgPlay::FState, ESPMode::ThreadSafe>(FRpgTarget{{},{},TEXT("me"),{}});
    TArray<FRpgWalkLanding> Landings;
    Board->OnFocusWalkLanded().AddLambda([&](const FRpgWalkLanding& Landing) { Landings.Add(Landing); });
    Play->bJoining = true;
    const FString Seat = TEXT("me");
    using Item = rpgwire::RecordBeat::Item;
    using Kind = rpgwire::Act::Kind;
    const std::string Spawn = R"({"member":"me","cell":{"x":-3,"y":4}})";
    auto At = [Board, &Seat](FIntPoint Cell) {
        AActor* Figure = Board->Figures.FindRef(Seat);
        return IsValid(Figure) && FVector2D(Figure->GetActorLocation()).Equals(CentreOf(Cell), 0.01);
    };
    Play->AcceptBeat(TEXT("joined_at"), Read(Spawn), {});
    TestFalse(TEXT("original joined_at does not even seed a cell before the snapshot"), Board->HasFigure(Seat) || Board->CellOf(Seat));

    rpgwire::SeatOpening Opening;
    Opening.where.emplace(-9, 10);
    Opening.atlas.cells = {{-3,4}, {-4,5}, {-5,6}, {-6,7}, {-9,10}, {-10,11}};
    Opening.roster = {{"me", rpgwire::Member::Kind::Player, "Me"}, {"guard", rpgwire::Member::Kind::Monster, "Guard"}};
    Opening.record = {
        {Item::kEvent, "01", 0, {}, "joined_at", Spawn},
        {Item::kEvent, "02", 0, "walk", "moved", R"({"member":"me","position":{"x":-4,"y":5}})"},
        {Item::kEvent, "03", 0, "walk", "moved", R"({"member":"me","position":{"x":-5,"y":6}})"},
        {Item::kEvent, "04", 0, "walk", "moved", R"({"member":"me","position":{"x":-6,"y":7}})"},
        {Item::kEvent, "05", 0, "march", "relocated", R"({"member":"me","from":{"x":-6,"y":7},"to":{"x":-9,"y":10}})"},
        {Item::kEvent, "06", 0, {}, "moved", R"({"member":"guard","position":{"x":99,"y":99}})"},
    };
    auto Story = [](const char* Id, Kind Display, const char* Verb = "") {
        rpgwire::Act Act; Act.id = Id; Act.subject = "me"; Act.display = Display; Act.verb = Verb; return Act;
    };
    auto Words = Story("05", Kind::ScreenWords); Words.words = "The guards march you to the cells.";
    auto Relocated = Story("05", Kind::Relocate);
    Relocated.relocation.emplace(); Relocated.relocation->end = rpgwire::Relocation::End::Both;
    Relocated.relocation->to.emplace(-9, 10);
    Opening.story = {Story("04", Kind::Walk, "move"), Story("05", Kind::FadeOut), Words, Relocated, Story("05", Kind::FadeIn)};
    Opening.story_after = "05";
    Opening.record_after = "06"; // latest record-only position is not in the seat story
    Play->OnReady = [&](bool Ok, const FString&) {
        if (Ok) TestTrue(TEXT("first playable frame places actual actor at current Where"), At({-9,10}));
    };
    Play->InstallOpening(MoveTemp(Opening));
    Board->Tick(5.f);
    TestTrue(TEXT("retained walk and march are still, without fades or words on screen"),
        At({-9,10}) && Board->QueuedBoundary == 0 && Play->State->Presentation.Frame() == FRpgShowFrame{});
    TestTrue(TEXT("initial placement and catch-up produce no footfalls"), Landings.IsEmpty() && Play->DescribePlaybackTrace().IsEmpty());
    TestTrue(TEXT("retained walk, screen words and relocation remain readable"), Play->History->Num() == 3 &&
        (*Play->History)[0].bCatchUp && (*Play->History)[1].Words == Read(Words.words) && Play->History->Last().Kind == TEXT("Relocation"));
    TestFalse(TEXT("record-only movement supplies no other member's placement"), Board->HasFigure(TEXT("guard")) || Board->CellOf(TEXT("guard")));

    Play->AcceptRecord({Item::kEvent, "04", 0, "walk", "moved", R"({"member":"me","position":{"x":-6,"y":7}})"});
    Play->AcceptRecord({Item::kEvent, "07", 0, {}, "joined_at", Spawn});
    TestTrue(TEXT("duplicate old movement and late joined_at leave the snapshot cell alone"), At({-9,10}) &&
        Board->CellOf(Seat) && *Board->CellOf(Seat) == FIntPoint(-9, 10) && Board->Waiting.IsEmpty());
    Play->AcceptRecord({Item::kEvent, "08", 0, "live", "moved", R"({"member":"me","position":{"x":-10,"y":11}})"});
    const auto* Step = Board->Waiting.FindByPredicate([&](const auto& Move) { return Move.Step.member == Seat; });
    TestTrue(TEXT("genuinely new walk starts at the snapshot, never the old join"), Step && Step->Step.from == FIntPoint(-9, 10));
    Board->Tick(0.f); Board->Tick(5.f);
    TestTrue(TEXT("live walk moves the actor to the new cell"), At({-10,11}) && Board->ReachedBoundary == 1);
    TestTrue(TEXT("first live landing after catch-up emits exactly once"), Landings.Num() == 1 && Landings[0].Cell == FIntPoint(-10,11));

    Play->AcceptRecord({Item::kEvent, "09", 0, {}, "exited", R"({"member":"me"})"});
    TestTrue(TEXT("a live seat change invalidates placement instead of reseating"), !Play->bReady && !Board->HasFigure(Seat));
    World->DestroyWorld(false);
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRpgShadowSightingTest, "RpgClient.RpgBoard.Native.ShadowClearedByNoPositionSighting", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRpgShadowSightingTest::RunTest(const FString& Parameters)
{
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
    auto* Board = World->SpawnActor<ARpgBoard>();
    auto* Play = URpgPlay::Create(Board, Board, {}, {}, {});
    const FString Member = TEXT("shadow-test");
    Board->PlaceFigure(Member, ERpgSide::Npc, FIntPoint(1, 1));
    Board->ShadowFigure(Member);
    Play->State = MakeShared<URpgPlay::FState, ESPMode::ThreadSafe>(FRpgTarget{});
    rpgwire::Sighting Held; Held.id = "shadow-test"; Held.has_position = true; Held.cell = {1,1};
    Play->QueueView(0, {{Held}});
    TestTrue(TEXT("a sighting with a position retains the shadow until gain"), Board->HasShadow(Member));
    Held.has_position = false;
    Play->QueueView(0, {{Held}});
    TestFalse(TEXT("no position clears the shadow"), Board->HasShadow(Member));
    World->DestroyWorld(false);
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRpgFloorLandingsTest, "RpgBoard.Sight.CornerFloorLandsInOrderAcrossIndependentStreams", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRpgFloorLandingsTest::RunTest(const FString& Parameters)
{
    const TArray<TArray<FIntPoint>> Batches{
        {{-5,7},{-5,8},{-5,9},{-5,10},{-5,11}}, {{-4,7},{-4,8},{-4,9},{-3,7},{-3,8}},
        {{-4,10},{-3,9},{-2,7},{-2,8},{-1,7}}};
    const FIntPoint Start(-5,15);
    for (const bool StoryFirst : {true,false})
    {
        UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
        auto* Board = World->SpawnActor<ARpgBoard>();
        auto* Play = URpgPlay::Create(Board, Board, {}, {}, {});
        Play->State = MakeShared<URpgPlay::FState, ESPMode::ThreadSafe>(FRpgTarget{{},{},TEXT("me"),{}});
        Play->bReady = true; Play->State->bRefreshing = true;
        Play->State->Start = Start; Play->State->KnownCells = {Start};
        Board->SetFocus(TEXT("me")); Board->PlaceFigure(TEXT("me"), ERpgSide::Player, Start);
        Board->BuildFloor({Start}, Start);
        auto Story = [&] {
            Play->QueueFloor(TEXT("12"), Batches[0]); Play->QueueFloor(TEXT("25"), Batches[1]);
            Play->QueueFloor(TEXT("32"), Batches[2]); Play->QueueFloor(TEXT("32"), Batches[2]);
        };
        auto Record = [&](const TCHAR* Id, const TCHAR* Name, const TCHAR* Fields, const TCHAR* Act) {
            Play->State->RecordCursor = Id; Play->AcceptBeat(Name, Fields, Act);
        };
        if (StoryFirst) Story();
        Record(TEXT("11"),TEXT("moved"),TEXT("{\"member\":\"me\",\"position\":{\"x\":-6,\"y\":15}}"),TEXT("walk"));
        Record(TEXT("12"),TEXT("cells_revealed"),TEXT("{}"),TEXT("walk"));
        Record(TEXT("21"),TEXT("moved"),TEXT("{\"member\":\"me\",\"position\":{\"x\":-6,\"y\":14}}"),TEXT("walk"));
        Record(TEXT("23"),TEXT("moved"),TEXT("{\"member\":\"patrol\",\"position\":{\"x\":-2,\"y\":8}}"),TEXT("other"));
        Record(TEXT("25"),TEXT("cells_revealed"),TEXT("{}"),TEXT("walk"));
        Record(TEXT("31"),TEXT("moved"),TEXT("{\"member\":\"me\",\"position\":{\"x\":-7,\"y\":14}}"),TEXT("walk"));
        Record(TEXT("32"),TEXT("cells_revealed"),TEXT("{}"),TEXT("walk"));
        TArray<FIntPoint> Snapshot{Start}; for (const auto& Batch : Batches) Snapshot.Append(Batch);
        Play->RefreshLayout({Snapshot, Start, {}, 0});
        if (!StoryFirst) Story();
        Board->Tick(0);
        TArray<FIntPoint> Expected{Start};
        for (const auto& Batch : Batches)
        {
            Board->Tick(0.39); TestTrue(TEXT("no future floor between landings, even after full atlas"), Board->KnownCells == Expected);
            Board->Tick(0.02); Expected.Append(Batch);
            TestTrue(TEXT("only the landed step's five exact hexes, once"), Board->KnownCells == Expected);
        }
        World->DestroyWorld(false);
    }
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOneRollRevealTest, "RpgBoard.Roll.OneRevealFeedsBoardAndHistory", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FOneRollRevealTest::RunTest(const FString&)
{
    UWorld* World = UWorld::CreateWorld(EWorldType::Game,false);
    auto* Board = World->SpawnActor<ARpgBoard>(); auto* Play = URpgPlay::Create(Board,Board,{},{},{});
    Play->State = MakeShared<URpgPlay::FState,ESPMode::ThreadSafe>(FRpgTarget{{},{},TEXT("me"),{}}); Play->bReady = true;
    rpgwire::Sighting seen; seen.id="gate-1"; seen.has_position=seen.current_sight=true; seen.standing=1;
    const FString Id(TEXT("gate-1")); Board->PlaceFigure(Id,ERpgSide::Monster,{0,0}); Play->QueueView(0,{{seen}});
    const uint64 Ticket=Play->BeginRoll(Id); seen.standing=2; auto other=seen; other.id="other";
    Play->QueueView(0,{{seen,other}});
    rpgwire::Act hit; hit.display=rpgwire::Act::Kind::Attack; hit.act="attack:one"; hit.subject="me"; hit.target="gate-1"; hit.detail="hit"; hit.damage=4;
    hit.check.emplace().total=20; hit.check->against=13; hit.check->faces={15}; Play->AcceptStory(hit);
    auto fall=rpgwire::Act{}; fall.display=rpgwire::Act::Kind::Fall; fall.subject="gate-1"; fall.act=hit.act; Play->AcceptStory(fall);
    FRpgRollResult Result; Result.Check.Total=20; Result.Check.Against=13; Result.Check.Faces={15}; Result.Verdict=TEXT("Hit");
    Play->State->Roll.Ready(Ticket,Result);
    Play->FinishRoll(Ticket+1);
    TestTrue(TEXT("a rolling card does not expose the received result"), Play->BuildPanel().Roll.Phase==ERpgRollPhase::Rolling && !Play->BuildPanel().Roll.Result);
    TestTrue(TEXT("until the matching roll settles: prior pose and no outcome in either reader"), Play->BuildPanel().Standing.FindRef(Id)==1 && !Board->Downed.FindRef(Id) && Play->History->IsEmpty());
    TestEqual(TEXT("unrelated standing is not held"), Play->BuildPanel().Standing.FindRef(TEXT("other")),2);
    Play->FinishRoll(Ticket); Play->FinishRoll(Ticket);
    TestTrue(TEXT("one release shows the actual fall once and preserves the related check"), Play->BuildPanel().Standing.FindRef(Id)==2 && Board->Downed.FindRef(Id) && Play->History->Num()==2 && (*Play->History)[0].bCue && (*Play->History)[0].Check && (*Play->History)[0].Group==(*Play->History)[1].Group && (*Play->History)[1].Sentence.Contains(TEXT("falls")));
    auto Settled = Play->BuildPanel().Roll;
    TestTrue(TEXT("settled die and retained check agree without parsing text"), Settled.Phase==ERpgRollPhase::Settled && Settled.Result && Play->History->Num() && (*Play->History)[0].Check && Settled.Result->Check.Summary(true) == (*Play->History)[0].Check->Summary(true));
    seen.standing=1; Play->QueueView(0,{{seen}}); auto Second=Play->BeginRoll(Id); Play->FinishRoll(Second); Play->AcceptStory(hit);
    TestTrue(TEXT("cancellation before a roll produces no fake die"), Play->BuildPanel().Roll.Phase==ERpgRollPhase::Hidden);
    TestTrue(TEXT("hit alone never lowers the target; late story is not stranded"), !Board->Downed.FindRef(Id) && Play->History->Num()==3);
    World->DestroyWorld(false); return !HasAnyErrors();
}

namespace
{
    bool TraceShows(const URpgPlay* Play, const FString& Cue, const FString& Marker, const FString& Effect)
    {
        return Play->DescribePlaybackTrace().ContainsByPredicate([&](const FString& Row) {
            return Row.Contains(Cue) && Row.Contains(Marker) && Row.Contains(Effect);
        });
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRpgWalkLandingTest, "RpgBoard.Playback.FocusedWalkLandingIsIndependent", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRpgWalkLandingTest::RunTest(const FString&)
{
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
    auto* Board = World->SpawnActor<ARpgBoard>();
    Board->SetFocus(TEXT("me"));
    Board->PlaceFigure(TEXT("me"), ERpgSide::Player, {0,0});
    Board->PlaceFigure(TEXT("other"), ERpgSide::Npc, {0,2});
    TArray<FRpgWalkLanding> First, Second;
    const auto One = Board->OnFocusWalkLanded().AddLambda([&](const FRpgWalkLanding& Landing) { First.Add(Landing); });
    const auto Two = Board->OnFocusWalkLanded().AddLambda([&](const FRpgWalkLanding& Landing) { Second.Add(Landing); });
    auto Step = [](FMotionStep::Kind Kind, const TCHAR* Member, FIntPoint From, FIntPoint To) {
        FMotionStep Result; Result.kind = Kind; Result.member = Member; Result.from = From; Result.to = To; return Result;
    };
    Board->Enqueue({Step(FMotionStep::Kind::Turn,TEXT("me"),{0,0},{0,0}),
        Step(FMotionStep::Kind::Walk,TEXT("other"),{0,2},{1,2}),
        Step(FMotionStep::Kind::Walk,TEXT("me"),{0,0},{1,0}),
        Step(FMotionStep::Kind::Walk,TEXT("me"),{1,0},{2,0})});
    TestTrue(TEXT("queued movement and initial placement emit nothing"), First.IsEmpty() && Second.IsEmpty());
    Board->Tick(0.f); Board->Tick(.2f);
    TestTrue(TEXT("partial movement emits nothing"), First.IsEmpty() && Second.IsEmpty());
    Board->Tick(.21f); Board->Tick(.41f);
    TestTrue(TEXT("two independent observers see two ordered walks without floor"), First.Num() == 2 && Second.Num() == 2 &&
        First[0].Boundary == 1 && First[1].Boundary == 2 && First[0].Cell == FIntPoint(1,0) && First[1].Cell == FIntPoint(2,0) &&
        Second[0].Boundary == 1 && Second[1].Boundary == 2);
    Board->OnFocusWalkLanded().Remove(One);
    Board->Enqueue({Step(FMotionStep::Kind::Walk,TEXT("me"),{2,0},{3,0})});
    Board->Tick(0.f); Board->Tick(.2f); Board->StopMotion(TEXT("me")); Board->Tick(1.f);
    TestTrue(TEXT("cancelled walk emits nothing"), First.Num() == 2 && Second.Num() == 2);
    Board->Enqueue({Step(FMotionStep::Kind::Walk,TEXT("me"),{2,0},{4,0})});
    Board->Tick(0.f); Board->Tick(.41f);
    TestTrue(TEXT("unsubscribe is independent"), First.Num() == 2 && Second.Num() == 3);
    Board->OnFocusWalkLanded().Remove(Two);
    int32 Calls = 0;
    Board->OnFocusWalkLanded().AddLambda([&](const FRpgWalkLanding&) { ++Calls; Board->Clear(); });
    Board->Enqueue({Step(FMotionStep::Kind::Walk,TEXT("me"),{4,0},{5,0}), Step(FMotionStep::Kind::Walk,TEXT("other"),{1,2},{2,2})});
    Board->Tick(0.f); Board->Tick(.41f);
    TestEqual(TEXT("consumer may clear safely after motion iteration"), Calls, 1);
    Board->SetFocus(TEXT("me")); Board->PlaceFigure(TEXT("me"), ERpgSide::Player, {0,0});
    Board->Enqueue({Step(FMotionStep::Kind::Walk,TEXT("me"),{0,0},{1,0})});
    Board->Tick(0.f); Board->Tick(.41f);
    TestEqual(TEXT("clear drops stale seat subscriptions"), Calls, 1);

    Board->Clear(); Board->SetFocus(TEXT("me")); Board->PlaceFigure(TEXT("me"), ERpgSide::Player, {0,0});
    int32 NewSeatCalls = 0;
    bool BoundaryReached = false;
    Board->Enqueue({Step(FMotionStep::Kind::Walk,TEXT("me"),{0,0},{1,0})});
    Board->AtBoundary(1, [&] {
        BoundaryReached = true;
        Board->Clear();
        Board->OnFocusWalkLanded().AddLambda([&](const FRpgWalkLanding&) { ++NewSeatCalls; });
    });
    Board->Tick(0.f); Board->Tick(.41f);
    TestTrue(TEXT("boundary callback clears after the actual walk lands"), BoundaryReached);
    TestEqual(TEXT("completed old-seat marker is not delivered to new subscription"), NewSeatCalls, 0);
    Board->SetFocus(TEXT("me")); Board->PlaceFigure(TEXT("me"), ERpgSide::Player, {0,0});
    Board->Enqueue({Step(FMotionStep::Kind::Walk,TEXT("me"),{0,0},{1,0})});
    Board->Tick(0.f); Board->Tick(.41f);
    TestEqual(TEXT("new subscription receives its own seat's walk"), NewSeatCalls, 1);
    World->DestroyWorld(false); return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FInspectorFloorTest, "RpgBoard.PlaybackInspector.FloorExplainsItsOwnLanding", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FInspectorFloorTest::RunTest(const FString&)
{
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
    auto* Board = World->SpawnActor<ARpgBoard>(); auto* Play = URpgPlay::Create(Board, Board, {}, {}, {});
    Play->State = MakeShared<URpgPlay::FState, ESPMode::ThreadSafe>(FRpgTarget{{},{},TEXT("me"),{}});
    Play->bReady = true; Play->State->bRefreshing = true;
    Board->SetFocus(TEXT("me")); Board->PlaceFigure(TEXT("me"), ERpgSide::Player, {0,0});
    Board->PlaceFigure(TEXT("patrol"), ERpgSide::Npc, {0,3});
    TArray<FRpgWalkLanding> Observed;
    const FDelegateHandle Subscription = Board->OnFocusWalkLanded().AddLambda([&](const FRpgWalkLanding& Landing) { Observed.Add(Landing); });
    auto Move = [&](const TCHAR* Id, const TCHAR* Who, const int X) {
        Play->State->RecordCursor = Id;
        Play->AcceptBeat(TEXT("moved"), FString::Printf(TEXT("{\"member\":\"%s\",\"position\":{\"x\":%d,\"y\":0}}"), Who,X), Who);
    };
    Play->QueueFloor(TEXT("batch22"), {{4,1},{4,2}});
    TestTrue(TEXT("receipt precedes marker assignment"), TraceShows(Play,TEXT("batch22"),TEXT("received"),TEXT("2 hex")));
    Move(TEXT("batch10"),TEXT("me"),1); Move(TEXT("batch20"),TEXT("me"),2);
    Move(TEXT("batch21"),TEXT("patrol"),4); Move(TEXT("batch30"),TEXT("me"),3);
    TestTrue(TEXT("the observation waits for my second landing, not the patrol"), TraceShows(Play,TEXT("batch22"),TEXT("waiting"),TEXT("(2,0)")));
    Board->Tick(0); Board->Tick(.2f);
    TestEqual(TEXT("no marker before landing"), Observed.Num(), 0);
    Board->Tick(.21f);
    TestTrue(TEXT("first actual focused landing"), Observed.Num() == 1 && Observed[0].Member == TEXT("me") && Observed[0].Boundary == 1 && Observed[0].Cell == FIntPoint(1,0));
    TestTrue(TEXT("inspector independently reports first footfall"), TraceShows(Play,TEXT("Footfall 1"),TEXT("boundary 1"),TEXT("(1,0)")));
    TestFalse(TEXT("not released at the first landing"), TraceShows(Play,TEXT("batch22"),TEXT("board"),TEXT("added")));
    Board->Tick(.41f);
    TestTrue(TEXT("second actual focused landing"), Observed.Num() == 2 && Observed[1].Boundary == 2 && Observed[1].Cell == FIntPoint(2,0));
    TestTrue(TEXT("inspector independently reports second footfall"), TraceShows(Play,TEXT("Footfall 2"),TEXT("boundary 2"),TEXT("(2,0)")));
    TestTrue(TEXT("actual floor consumer released at step two"), TraceShows(Play,TEXT("batch22"),TEXT("(2,0)"),TEXT("board added 2")));
    Board->Tick(.41f); Play->QueueFloor(TEXT("batch23"), {{4,3}});
    TestEqual(TEXT("late floor does not create a footfall"), Observed.Num(), 3);
    Board->OnFocusWalkLanded().Remove(Subscription);
    TestTrue(TEXT("a late batch does not claim a new footfall"), TraceShows(Play,TEXT("batch23"),TEXT("already landed"),TEXT("board added 1")));
    Play->QueueFloor(TEXT("batch24"), {{4,3}});
    TestTrue(TEXT("a second observation of known floor reports no draw"), TraceShows(Play,TEXT("batch24"),TEXT("already landed"),TEXT("already known; no draw")));
    const FDelegateHandle InspectorHandle = Play->LandingSubscription;
    TestTrue(TEXT("inspector has a landing subscription"), InspectorHandle.IsValid());
    Play->Retire();
    TestFalse(TEXT("retire resets the inspector handle"), Play->LandingSubscription.IsValid());
    TestFalse(TEXT("retire actually removed the inspector delegate"), Board->OnFocusWalkLanded().Remove(InspectorHandle));
    World->DestroyWorld(false); return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FInspectorRollTest, "RpgBoard.PlaybackInspector.RollExplainsHistoryRelease", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FInspectorRollTest::RunTest(const FString&)
{
    UWorld* World = UWorld::CreateWorld(EWorldType::Game,false);
    auto* Board = World->SpawnActor<ARpgBoard>(); auto* Play = URpgPlay::Create(Board,Board,{},{},{});
    Play->State = MakeShared<URpgPlay::FState,ESPMode::ThreadSafe>(FRpgTarget{{},{},TEXT("me"),{}});
    const auto Ticket = Play->BeginRoll(TEXT("guard"));
    rpgwire::Act Hit; Hit.display=rpgwire::Act::Kind::Attack; Hit.id="hitA"; Hit.subject="me"; Hit.target="guard"; Hit.detail="hit";
    Play->AcceptStory(Hit); Play->State->Roll.Ready(Ticket,{});
    TestTrue(TEXT("one seat hit waits on the specific die"), TraceShows(Play,TEXT("roll 1"),TEXT("hitA"),TEXT("held")));
    auto Held = Play->DescribePlaybackTrace(); Play->FinishRoll(Ticket+1,true);
    TestTrue(TEXT("invented settle releases nothing"), Play->DescribePlaybackTrace()==Held);
    Play->FinishRoll(Ticket,true);
    TestTrue(TEXT("the visible settle released the real buffered history"), TraceShows(Play,TEXT("roll 1"),TEXT("die settled"),TEXT("history +1")));
    const auto End = Play->DescribePlaybackTrace(); Play->FinishRoll(Ticket,true);
    TestTrue(TEXT("no double release"), Play->DescribePlaybackTrace()==End);
    Hit.id="hitB"; Play->AcceptStory(Hit);
    TestTrue(TEXT("late story went straight to history"), TraceShows(Play,TEXT("hitB"),TEXT("on receipt"),TEXT("history +1")));
    const auto Second = Play->BeginRoll(TEXT("guard")); Play->State->Roll.Ready(Second,{}); Play->FinishRoll(Second);
    TestTrue(TEXT("invisible die explicitly skipped"), TraceShows(Play,TEXT("roll 2"),TEXT("no visible settle"),TEXT("history +0")));
    TestFalse(TEXT("skip never asserts that a settle was drawn"), TraceShows(Play,TEXT("roll 2"),TEXT("die settled"),TEXT("history")));
    World->DestroyWorld(false); return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRpgPatrolLandingTest, "RpgBoard.Sight.PatrolMemoryAndItsWithdrawalLandWithTheObserver", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRpgPatrolLandingTest::RunTest(const FString& Parameters)
{
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
    auto* Board = World->SpawnActor<ARpgBoard>();
    auto* Play = URpgPlay::Create(Board, Board, {}, {}, {});
    const FString Guard(TEXT("gate-2")), Player(TEXT("player"));
    Play->State = MakeShared<URpgPlay::FState, ESPMode::ThreadSafe>(FRpgTarget{{}, {}, Player, {}});
    Play->State->bRefreshing = true; // no RPCs; the test supplies the seat's answers
    Play->bReady = true;
    const FIntPoint A(-4,10), B(-2,8);
    Board->SetFocus(Player);
    Board->PlaceFigure(Player, ERpgSide::Player, {-8,17});
    Board->PlaceFigure(Guard, ERpgSide::Monster, A);
    rpgwire::Sighting Seen; Seen.id = "gate-2"; Seen.cell = {-4,10}; Seen.standing = 1; Seen.has_position = true; Seen.current_sight = true;
    Play->QueueView(0, {{Seen}});
    rpgwire::Sighting Empty = Seen; Empty.has_position = false; Empty.current_sight = false;
    Play->State->RecordCursor = TEXT("r1");
    Play->AcceptViewRead(TEXT("r2"), 0, {{Empty}});
    TestTrue(TEXT("latest-only view ahead of the delivered cut is not shown"), Board->HasFigure(Guard) && Play->State->AwaitRecord == TEXT("r2"));
    auto Move = [&](const FString& Id, FIntPoint To) {
        Play->AcceptBeat(TEXT("moved"), FString::Printf(TEXT("{\"member\":\"%s\",\"position\":{\"x\":%d,\"y\":%d}}"), *Id, To.X, To.Y), TEXT("walk"));
    };
    Move(Player, {-7,17}); Move(Guard, B);
    // Delivery can straddle frames, not just arrive all in the same tick.
    Board->Tick(0); Board->Tick(0.1);
    if (const auto Figure = Board->Figures.FindRef(Guard))
        TestTrue(TEXT("buffered patrol must not run ahead of an unresolved observer step"), FVector2D(Figure->GetActorLocation()).Equals(CentreOf(A), 0.01));
    Play->AcceptBeat(TEXT("sighted"), TEXT("{\"beat\":\"sighted\",\"observer\":\"player\",\"lost\":[\"gate-2\"]}"), TEXT("walk"));
    Move(Player, {-8,17});
    Play->AcceptBeat(TEXT("sighted"), TEXT("{\"beat\":\"sighted\",\"observer\":\"player\",\"knowledge_changed\":true}"), TEXT("return"));
    Move(Player, {-9,17}); // no further sight change; do not wait for the whole walk
    Play->QueueView(3, {{Empty}});
    Board->Tick(0.1);
    TestTrue(TEXT("guard stays live before stepping out of sight"), Board->HasFigure(Guard));
    if (const auto Figure = Board->Figures.FindRef(Guard))
        TestTrue(TEXT("incoming hidden patrol is not animated ahead of the loss"), FVector2D(Figure->GetActorLocation()).Equals(CentreOf(A), 0.01));
    Board->Tick(0.21);
    TestTrue(TEXT("loss on first landing leaves a ghost"), Board->HasShadow(Guard));
    if (const auto Ghost = Board->Shadows.FindRef(Guard))
        TestTrue(TEXT("ghost is at last observed A, never the ledger endpoint B"), FVector2D(Ghost->GetActorLocation()).Equals(CentreOf(A), 0.01));
    Board->Tick(0.2);
    TestTrue(TEXT("future view has not withdrawn the ghost between steps"), Board->HasShadow(Guard));
    Board->Tick(0.21);
    TestFalse(TEXT("empty on second landing, no regain required"), Board->HasShadow(Guard) || Board->HasFigure(Guard));

    // Separate route: a held sighting can hydrate a ghost even if no live
    // figure exists yet. Regain comes from the new sighting, not Cells.
    rpgwire::Member Identity; Identity.id = "gate-2"; Identity.kind = rpgwire::Member::Kind::Monster;
    Play->State->Identities.push_back(Identity);
    Seen.current_sight = false;
    Play->QueueView(2, {{Seen}});
    TestTrue(TEXT("reconnect shows held A as a shadow, not a live figure"), Board->HasShadow(Guard) && !Board->HasFigure(Guard));
    Seen.current_sight = true; Seen.cell = {-3,9};
    Play->QueueView(3, {{Seen}});
    TestTrue(TEXT("ghost persists before the regain landing"), Board->HasShadow(Guard));
    Board->Tick(0.41);
    const auto Regained = Board->Figures.FindRef(Guard);
    TestTrue(TEXT("regain draws one live figure at the disclosed cell, not ledger B"), Regained && !Board->HasShadow(Guard) &&
        FVector2D(Regained->GetActorLocation()).Equals(CentreOf({-3,9}), 0.01));
    World->DestroyWorld(false);
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRpgShadowLayoutTest, "RpgClient.RpgBoard.Native.CellsRevealedClearsNothing", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRpgShadowLayoutTest::RunTest(const FString& Parameters)
{
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
    auto* Board = World->SpawnActor<ARpgBoard>();
    auto* Play = URpgPlay::Create(Board, Board, {}, {}, {});
    Play->State = MakeShared<URpgPlay::FState, ESPMode::ThreadSafe>(FRpgTarget{});
    Play->bReady = true;
    // Suppress wire calls; this beat is only the layout consumer under test.
    Play->State->bRefreshing = true;
    const FString Member = TEXT("shadow-test");
    Play->State->Identities = {{"shadow-test", rpgwire::Member::Kind::Monster, "Shadow"}};
    rpgwire::Sighting Memory;
    Memory.id = "shadow-test"; Memory.cell = {1, 1}; Memory.has_position = true;
    Play->QueueView(0, {{Memory}});
    const FIntPoint* Cell = Board->CellOf(Member);
    TestTrue(TEXT("shadow has a recorded cell at (1,1)"), Cell && *Cell == FIntPoint(1, 1));
    Play->AcceptBeat(TEXT("cells_revealed"), TEXT("{\"scenery\":[{\"x\":1,\"y\":1}]}"), TEXT("fixture"));
    TestTrue(TEXT("layout is not a current sighting"), Board->HasShadow(Member));
    World->DestroyWorld(false);
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRpgRelocationBoundaryTest, "RpgBoard.Show.FocusedRelocationOrdersMotionAndObservations", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRpgRelocationBoundaryTest::RunTest(const FString&)
{
    using Item = rpgwire::RecordBeat::Item;
    using Kind = rpgwire::Act::Kind;
    for (const bool StoryFirst : {false, true})
    {
        AddInfo(StoryFirst ? TEXT("Story first") : TEXT("Record first"));
        UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
        auto* Board = World->SpawnActor<ARpgBoard>();
        auto* Play = URpgPlay::Create(Board, Board, {}, {}, {});
        const FString Seat(TEXT("me"));
        const FIntPoint Start(0,0), First(1,0), Departure(2,0), Arrival(9,9), Next(10,9), Last(11,9);
        Play->State = MakeShared<URpgPlay::FState, ESPMode::ThreadSafe>(FRpgTarget{{},{},Seat,{}});
        Play->bReady = true; Play->State->bRefreshing = true;
        Play->State->KnownCells = {Start};
        Board->SetFocus(Seat);
        Board->PlaceFigure(Seat, ERpgSide::Player, Start);
        Board->PlaceFigure(TEXT("other"), ERpgSide::Npc, {5,5});
        TArray<FRpgWalkLanding> Landings;
        Board->OnFocusWalkLanded().AddLambda([&](const FRpgWalkLanding& Landing) { Landings.Add(Landing); });
        Board->Cells.Add(Seat, Start);
        Board->BuildFloor({Start}, Start);
        auto At = [&](const FString& Member, FIntPoint Cell) {
            const auto* Figure = Board->Figures.FindRef(Member).Get();
            return Figure && FVector2D(Figure->GetActorLocation()).Equals(CentreOf(Cell), .01);
        };
        auto Move = [&](const char* Id, const char* Who, FIntPoint Cell) {
            Play->AcceptRecord({Item::kEvent, Id, 0, "walk", "moved", Wire(FString::Printf(
                TEXT("{\"member\":\"%s\",\"position\":{\"x\":%d,\"y\":%d}}"), *Read(Who), Cell.X, Cell.Y))});
        };
        auto Floor = [&](const char* Id, FIntPoint Cell) {
            rpgwire::Act Observation;
            Observation.id = Id; Observation.floor = rpgwire::FloorDiscovery{"me", {}, {{Cell.X,Cell.Y}}};
            Play->AcceptDeliveredStory(Observation);
        };
        auto View = [&](uint64 Boundary, const char* Id, FIntPoint Cell) {
            rpgwire::Sighting Seen;
            Seen.id = Id; Seen.has_position = Seen.current_sight = true; Seen.cell = {Cell.X,Cell.Y};
            Play->AcceptViewRead({}, Boundary, {{Seen}});
        };
        auto Present = [&] {
            Floor("16", Departure);
            rpgwire::Act Fade; Fade.subject = "me"; Fade.id = "17"; Fade.display = Kind::FadeOut;
            Play->AcceptDeliveredStory(Fade);
            rpgwire::Act Words = Fade; Words.id = "18"; Words.display = Kind::ScreenWords; Words.words = "The guards march you to the cells.";
            Play->AcceptDeliveredStory(Words);
            rpgwire::Act Cut = Fade; Cut.id = "20"; Cut.display = Kind::Relocate;
            Cut.relocation.emplace(); Cut.relocation->end = rpgwire::Relocation::End::Both;
            Cut.relocation->from.emplace(Departure.X, Departure.Y); Cut.relocation->to.emplace(Arrival.X, Arrival.Y);
            Play->AcceptDeliveredStory(Cut);
            Floor("23", Arrival);
            Fade.id = "24"; Fade.display = Kind::FadeIn;
            Play->AcceptDeliveredStory(Fade);
        };

        Move("10", "me", First);
        Floor("11", First);
        Play->AcceptRecord({Item::kEvent, "11", 0, "walk", "cells_revealed", "{}"});
        View(Board->QueuedBoundary, "first", First);
        Board->AtBoundary(Board->QueuedBoundary, [&] { TestTrue(TEXT("first callback sees the actual first footfall"), At(Seat, First)); });
        Move("12", "other", {6,5});
        Board->Tick(0.f); Board->Tick(.1f);
        TestTrue(TEXT("setup: focused step is mid-transform"), !At(Seat, Start) && !At(Seat, First));
        if (StoryFirst)
        {
            Present();
            Board->Tick(RpgLook::kShowFadeSeconds + RpgLook::kShowWordsSeconds);
            TestTrue(TEXT("story cannot jump past earlier record, even when the words finish"),
                At(Seat, First) && Play->State->KnownCells.Contains(First) && Play->BuildPanel().Presentation.Fade == 1.f);
        }

        Move("15", "me", Departure);
        Play->AcceptRecord({Item::kEvent, "16", 0, "walk", "cells_revealed", "{}"});
        Board->AtBoundary(Board->QueuedBoundary, [&] { TestTrue(TEXT("queued departure step really lands before its callbacks"), At(Seat, Departure)); });
        const std::string Endpoints = R"({"member":"me","end":"both","cause":"consequences:relocate","from":{"x":2,"y":0},"to":{"x":9,"y":9}})";
        Play->AcceptRecord({Item::kEvent, "20", 0, "march", "relocated", Endpoints});
        Play->AcceptRecord({Item::kEvent, "21", 0, "march", "relocated", Endpoints}); // another witness, not another cut
        Play->AcceptRecord({Item::kEvent, "23", 0, "march", "cells_revealed", "{}"});
        View(Board->QueuedBoundary, "arrival", Arrival);
        bool CutReleased = false;
        Board->AtBoundary(Board->QueuedBoundary, [&] { CutReleased = At(Seat, Arrival); });
        Move("30", "me", Next); Move("40", "me", Last);
        Play->AcceptRecord({Item::kEvent, "41", 0, "walk", "cells_revealed", "{}"});
        const uint64 LaterBoundary = Board->QueuedBoundary;
        View(LaterBoundary, "next", Last);
        bool LaterReleased = false;
        Board->AtBoundary(LaterBoundary, [&] { LaterReleased = At(Seat, Last); });
        TestFalse(TEXT("record receipt alone discloses no unvisited floor or observation"),
            Play->State->KnownCells.Contains(Departure) || Play->State->KnownCells.Contains(Arrival) || Play->State->Observed.Contains(TEXT("arrival")));

        Board->Tick(.41f);
        if (!StoryFirst)
        {
            Board->Tick(.41f); Board->Tick(.41f);
            TestTrue(TEXT("cut placeholder stays queued, never starts motion, and holds newer walks"),
                At(Seat, Departure) && !CutReleased && !Board->Playing.Contains(Seat) && Board->NextRelocationId());
            TestEqual(TEXT("waiting at a cut produces no relocation footfall"), Landings.Num(), 2);
            Present(); // older authoritative floor is late, but the departure was really visited
            TestTrue(TEXT("late departure floor is released at the genuinely reached step"), Play->State->KnownCells.Contains(Departure));
            Board->Tick(RpgLook::kShowFadeSeconds);
        }
        Floor("41", Last);
        TestTrue(TEXT("unrelated mover finishes independently of the self cut"), At(TEXT("other"), {6,5}));
        Board->Tick(StoryFirst ? .41f : RpgLook::kShowWordsSeconds);
        TestTrue(TEXT("both earlier floor batches came from real visits"), Play->State->KnownCells.Contains(First) && Play->State->KnownCells.Contains(Departure));
        TestTrue(TEXT("relocation releases its own floor and view at the disclosed arrival"),
            At(Seat, Arrival) && CutReleased && Play->State->KnownCells.Contains(Arrival) && Play->State->Observed.Contains(TEXT("arrival")));
        TestTrue(TEXT("relocation boundary is not a footfall"), Landings.Num() == 2 && Landings[0].Boundary == 1 && Landings[1].Boundary == 2);
        TestFalse(TEXT("newer view and floor are still waiting for actual footsteps"),
            LaterReleased || Play->State->KnownCells.Contains(Last) || Play->State->Observed.Contains(TEXT("next")));
        TestTrue(TEXT("relocation does not overwrite a newer authoritative walk endpoint"), Board->CellOf(Seat) && *Board->CellOf(Seat) == Last);
        View(LaterBoundary, "delayed", Last); // read taken before the cut, returned after it
        TestFalse(TEXT("a delayed newer read still waits on its own boundary"), Play->State->Observed.Contains(TEXT("delayed")));
        Board->Tick(0.f); Board->Tick(.2f);
        const auto* Walking = Board->Figures.FindRef(Seat).Get();
        TestTrue(TEXT("newer walk starts at the arrival, not an earlier walk's endpoint"), Walking &&
            FVector2D(Walking->GetActorLocation()).Equals((CentreOf(Arrival) + CentreOf(Next)) / 2., .01));
        Board->Tick(.21f);
        TestTrue(TEXT("first already-received newer walk lands"), At(Seat, Next) && !LaterReleased);
        Board->Tick(.41f);
        TestTrue(TEXT("second newer walk releases its own floor and both observations"), At(Seat, Last) && LaterReleased &&
            Play->State->KnownCells.Contains(Last) && Play->State->Observed.Contains(TEXT("next")) && Play->State->Observed.Contains(TEXT("delayed")));
        TestTrue(TEXT("walk after relocation skips its boundary without skipping footfall count"), Landings.Num() == 4 && Landings[2].Boundary == 4 && Landings[3].Boundary == 5 &&
            TraceShows(Play, TEXT("Footfall 3"), TEXT("boundary 4"), TEXT("(10,9)")));
        View(Board->QueuedBoundary, "current", Last);
        TestTrue(TEXT("a current observation needs no compensating step"), Play->State->Observed.Contains(TEXT("current")));
        World->DestroyWorld(false);
    }

    for (const bool bMissing : {true, false})
    {
        UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
        auto* Board = World->SpawnActor<ARpgBoard>();
        auto* Play = URpgPlay::Create(Board, Board, {}, {}, {});
        Play->State = MakeShared<URpgPlay::FState, ESPMode::ThreadSafe>(FRpgTarget{{},{},TEXT("me"),{}});
        Play->bReady = true;
        Board->SetFocus(TEXT("me")); Board->PlaceFigure(TEXT("me"), ERpgSide::Player, {0,0});
        Play->AcceptRecord({Item::kEvent, "20", 0, "march", "relocated",
            R"({"member":"me","end":"both","from":{"x":0,"y":0},"to":{"x":9,"y":9}})"});
        bool Released = false;
        Board->AtBoundary(Board->QueuedBoundary, [&] { Released = true; });
        rpgwire::Act Story;
        Story.id = bMissing ? "21" : "20";
        if (!bMissing)
        {
            Story.display = Kind::Relocate; Story.subject = "me";
            Story.relocation.emplace(); Story.relocation->end = rpgwire::Relocation::End::Both;
            Story.relocation->from.emplace(0,0); Story.relocation->to.emplace(10,9);
        }
        Play->AcceptDeliveredStory(Story);
        Board->Tick(0.f);
        TestTrue(bMissing ? TEXT("story passed a missing cut: require a new snapshot") : TEXT("story disagrees with cut: require a new snapshot"),
            !Play->bReady && !Board->HasFigure(TEXT("me")) && !Released);
        World->DestroyWorld(false);
    }
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRpgMarchPresentationTest, "RpgClient.RpgBoard.Show.LiveMarchCoversWordsRelocatesAndRestores",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FRpgMarchPresentationTest::RunTest(const FString&)
{
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
    auto* Board = World->SpawnActor<ARpgBoard>();
    auto* Play = URpgPlay::Create(Board, Board, {}, {}, {});
    Play->State = MakeShared<URpgPlay::FState, ESPMode::ThreadSafe>(FRpgTarget{{},{},TEXT("observer"),{}});
    Play->State->Identities = {{"observer",rpgwire::Member::Kind::Player,"Observer"}, {"mover",rpgwire::Member::Kind::Player,"Mover"}};
    Play->State->Afforded_ = {1,{}};
    Play->bReady = true;
    Board->SetFocus(TEXT("observer"));
    Board->PlaceFigure(TEXT("observer"), ERpgSide::Player, {0,0});
    Board->PlaceFigure(TEXT("mover"), ERpgSide::Player, {-3,4});
    Board->Cells.Add(TEXT("observer"), {0,0});
    Board->Cells.Add(TEXT("mover"), {-3,4});

    auto Show = [](rpgwire::Act::Kind Kind, const char* Member, const char* Words = "") {
        rpgwire::Act Act; Act.display=Kind; Act.subject=Member; Act.words=Words; return Act;
    };
    auto Move = Show(rpgwire::Act::Kind::Relocate,"mover");
    Move.relocation.emplace(); Move.relocation->end=rpgwire::Relocation::End::Both;
    Move.relocation->from.emplace(-3.,4.); Move.relocation->to.emplace(-9.,10.);
    Play->AcceptStory(Show(rpgwire::Act::Kind::FadeOut,"mover"));
    Play->AcceptStory(Show(rpgwire::Act::Kind::ScreenWords,"mover","The guards march you to the cells."));
    Play->AcceptStory(Move);
    Play->AcceptStory(Show(rpgwire::Act::Kind::FadeIn,"mover"));

    Board->Tick(.2f);
    TestTrue(TEXT("the actual viewport model fades before words"), Play->BuildPanel().Presentation.Fade > 0.f && !Play->BuildPanel().Presentation.bWords);
    Board->Tick(.2f);
    const auto Words = Play->BuildPanel().Presentation;
    TestTrue(TEXT("the authored words, not guard speech, hold on black"), Words.Fade == 1.f && Words.bWords && Words.Words == TEXT("The guards march you to the cells."));
    TestTrue(TEXT("the mover still stands at the disclosed departure while the words read"), Board->CellOf(TEXT("mover")) && *Board->CellOf(TEXT("mover")) == FIntPoint(-3,4));
    Board->Tick(2.f);
    const auto* Relocated = Board->Figures.FindRef(TEXT("mover")).Get();
    TestTrue(TEXT("one named mover is relocated directly, never walked through tiles"), Relocated && !Board->Playing.Contains(TEXT("mover")) &&
        Board->CellOf(TEXT("mover")) && *Board->CellOf(TEXT("mover")) == FIntPoint(-9,10) &&
        FVector2D(Relocated->GetActorLocation()).Equals(CentreOf({-9,10}),.01));
    TestTrue(TEXT("ordinary controls remain offered during local playback"), Play->BuildPanel().Verbs.Num() == 1 && Play->BuildPanel().Verbs[0].Label == TEXT("Wait"));
    Board->Tick(.4f);
    TestTrue(TEXT("the normal view returns after fade in"), Play->BuildPanel().Presentation.Fade == 0.f && !Play->BuildPanel().Presentation.bWords);

    auto OldWords = Show(rpgwire::Act::Kind::ScreenWords,"mover","Already happened."); OldWords.catch_up=true;
    auto OldMove = Move; OldMove.catch_up=true;
    const auto BeforeCatchUp = Play->BuildPanel().Verbs;
    auto OldHail = Show(rpgwire::Act::Kind::Speech,"mover","Old hail");
    OldHail.target="observer"; OldHail.member_address=true; OldHail.catch_up=true;
    auto OldWait = Show(rpgwire::Act::Kind::Stay,"observer"); OldWait.catch_up=true;
    Play->AcceptStory(OldWords); Play->AcceptStory(OldMove); Play->AcceptStory(OldHail); Play->AcceptStory(OldWait); Board->Tick(3.f);
    TestTrue(TEXT("retained history neither adds verbs nor makes old hails replyable"),
        Play->BuildPanel().Verbs == BeforeCatchUp && Play->History->Last().bRoutine &&
        (*Play->History)[Play->History->Num()-2].ReplyMember.IsEmpty());
    TestTrue(TEXT("retained acts stay available as history without reopening the screen or backdating the mover"),
        Play->BuildPanel().Presentation.Fade == 0.f && Board->CellOf(TEXT("mover")) && *Board->CellOf(TEXT("mover")) == FIntPoint(-9,10) &&
        Play->History->ContainsByPredicate([](const FRpgStoryEntry& Row) { return Row.Sentence == TEXT("Already happened.") && Row.bCatchUp; }));

    auto Left = Show(rpgwire::Act::Kind::Relocate,"mover"); Left.relocation.emplace(); Left.relocation->end=rpgwire::Relocation::End::Left; Left.relocation->from.emplace(-9.,10.);
    Play->AcceptStory(Left); Board->Tick(0.f);
    TestTrue(TEXT("a left observer learns no destination and the unrelated observer remains"), !Board->CellOf(TEXT("mover")) && Board->CellOf(TEXT("observer")) && *Board->CellOf(TEXT("observer")) == FIntPoint(0,0));
    auto Arrived = Show(rpgwire::Act::Kind::Relocate,"mover"); Arrived.relocation.emplace(); Arrived.relocation->end=rpgwire::Relocation::End::Arrived; Arrived.relocation->to.emplace(-2.,7.);
    Play->AcceptStory(Arrived); Board->Tick(0.f);
    TestTrue(TEXT("an arrival restores only its named mover at its disclosed endpoint"), Board->CellOf(TEXT("mover")) && *Board->CellOf(TEXT("mover")) == FIntPoint(-2,7));
    auto Missing = Show(rpgwire::Act::Kind::Relocate,"mover"); Missing.relocation.emplace(); Missing.relocation->end=rpgwire::Relocation::End::Arrived;
    Play->AcceptStory(Missing); Board->Tick(0.f);
    TestTrue(TEXT("a missing endpoint is not guessed as origin"), !Board->CellOf(TEXT("mover")) && Board->CellOf(TEXT("observer")) && *Board->CellOf(TEXT("observer")) == FIntPoint(0,0));
    World->DestroyWorld(false);
    return !HasAnyErrors();
}
#endif

namespace
{
    FRpgPanelModel MakePanel(const rpgwire::Afforded& Offer, const FString& Acting, const FString& Me,
        const TMap<FString, int32>& Standing, const TArray<FString>& Record, const FString& WaitReason = {})
    {
        FRpgPanelModel Model{Acting, Acting == Me, Offer.clock, {}, Standing, Record, {}};
        const auto Say = FRpgSayAdapter::Project(Offer, {}, {});
        FRpgVerbButton End{kEndTurn, TEXT("End Turn"), false, {}, true};
        if (!Model.bMyTurn && !Acting.IsEmpty()) End.Reason = TEXT("not your turn — ") + Acting + TEXT(" acts");
        for (const auto& Row : Offer.declarations)
        {
            const FString Why = Row.available ? FString() : Read(Row.why);
            switch (Row.verb)
            {
            case kAttack: Model.Verbs.Add({kAttack, Row.attackName.empty() ? FString(TEXT("Attack")) : Read(Row.attackName), Row.available, Why, false, Read(Row.id)}); break;
            case kSpeak:
            {
                // Preserve the first declaration's position among the other verbs.
                if (Say.Button && !Model.Verbs.ContainsByPredicate([](const auto& V){ return V.Verb == kSpeak; }))
                    Model.Verbs.Add(*Say.Button);
                break;
            }
            case kEndTurn: End = {kEndTurn, TEXT("End Turn"), Row.available, Why, true}; break;
            default:
#if !UE_BUILD_SHIPPING
                Model.Record.Add(TEXT("Afford ") + Read(Row.verb_name) + TEXT(": ") + (Row.available ? TEXT("available") : TEXT("withheld: ") + Why));
#endif
                break;
            }
        }
        if (Offer.clock == 1) Model.Verbs.Add({URpgPlay::WaitVerb, TEXT("Wait"), true, WaitReason, true});
        else Model.Verbs.Add(MoveTemp(End));
        return Model;
    }
}

void URpgPlay::AddRecord(const FString& Line)
{
#if !UE_BUILD_SHIPPING
    if (Record.Num() == 8) Record.RemoveAt(0);
    Record.Add(Line);
#endif
}

namespace
{
FRpgInspection Inspect(const rpgwire::Declaration& action, const std::string& member, const FString& name)
{
    const auto focus = action.Focus(member);
    FRpgInspection answer;
    answer.Action = action.attackName.empty() ? FString(TEXT("Attack")) : Read(action.attackName);
    answer.Target = name; answer.Description = Read(action.description);
    answer.bAvailable = action.available && focus.candidateAvailable.value_or(false);
    answer.Refusal = Read(action.available ? focus.why : action.why);
    for (const auto& [key,value] : action.details) answer.Facts.Emplace(Read(key),Read(value));
    auto project = [](const auto& rows, auto& out) {
        for (const auto& e : rows) out.Add({Read(e.name),Read(e.description),Read(e.benefit),Read(e.reason),Read(e.source),e.state,e.participation});
    };
    project(focus.actor,answer.ActorEffects); project(focus.held,answer.HeldEffects);
    return answer;
}
}

FRpgPanelModel URpgPlay::BuildPanel() const
{
    if (!State) return {};
    auto Model = MakePanel(State->Afforded_, TurnMember, Read(State->Options.member), State->Standing, Record, WaitReason);
    Model.History = History;
    Model.Roll = State->Roll.Card;
    Model.Presentation = State->Presentation.Frame();
    Model.Restart = RestartPrompt.Stage; Model.RestartError = RestartError;
    if (!IsValid(Board) || bLeaving) return Model;
    const auto Say = FRpgSayAdapter::Project(State->Afforded_, DrawnSayMembers(), SpeechTarget);
    if (bReady && !bActing && !RestartPrompt.BlocksPlay()) Model.ReplyMembers = Say.ReplyMembers;
    auto label = [&](const FString& member) {
        const auto* id = FindIdentity(State->Identities, member);
        return id && !id->name.empty() ? Read(id->name) : FString(TEXT("Someone"));
    };
    if (State->Pinned)
    {
        Model.bHasPin = true;
        const auto& pin = State->Pinned.GetValue();
        if (Board->HasFigure(pin.Member))
            for (const auto& row : State->Afforded_.declarations)
                if (row.verb == kAttack && Read(row.id) == pin.Selector)
                {
                    for (const auto& target : row.targets)
                        if (Read(target.member) == pin.Member) { Model.PinnedInfo = Inspect(row,target.member,label(pin.Member)); break; }
                    break;
                }
    }
    if (ArmedVerb == kAttack)
    {
        Model.TargetSelector = AttackSelector;
        for (const auto& row : State->Afforded_.declarations)
        {
            if (row.verb != kAttack || !row.available || row.id.empty() || Read(row.id) != AttackSelector) continue;
            for (const auto& target : row.targets)
            {
                const auto member = Read(target.member);
                if (!Board->HasFigure(member)) continue;
                Model.TargetRows.Add({member,label(member),target.available});
                if (member == FocusMember) Model.FocusedInfo = Inspect(row,target.member,label(member));
            }
            break;
        }
        return Model;
    }
    if (ArmedVerb != kSpeak) return Model;
    Model.TargetRows = Say.TargetRows;
    Model.Choices = Say.Choices;
    Model.SelectedSpeaker = Say.SelectedSpeaker;
    return Model;
}

#if WITH_DEV_AUTOMATION_TESTS
#define RPG_PANEL_TEST(Class, Name) \
    IMPLEMENT_SIMPLE_AUTOMATION_TEST(Class, "RpgClient.RpgBoard.Panel." Name, \
        EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTwoSayTargetsTest, "RpgBoard.Say.TwoGuardsOneName", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FTwoSayTargetsTest::RunTest(const FString&)
{
    auto* World = UWorld::CreateWorld(EWorldType::Game,false);
    auto* Board = World->SpawnActor<ARpgBoard>(); auto* Play = URpgPlay::Create(Board,Board,{},{},{});
    Play->State = MakeShared<URpgPlay::FState,ESPMode::ThreadSafe>(FRpgTarget{}); Play->bReady = true;
    Play->State->Identities={{"door",{},"Guard"},{"bench",{},"Guard"}};
    Play->State->Afforded_={1,{{"withheld",kSpeak,0,false,"not yet"}, {"talk",kSpeak,0,true,{}, {},{{"door","ask","Who's there?",7,true},{"door","secret","Secret",1,false},{"bench","ask","How long?",9,true},{"lost","ask","Hello?",1,true}}}}};
    Board->PlaceFigure(TEXT("door"),ERpgSide::Npc,{1,0}); Board->PlaceFigure(TEXT("bench"),ERpgSide::Npc,{-1,0});
    int Sends=0;
    Play->TestAct=[&](const URpgPlay::FAct& Sent){
        TestEqual(TEXT("only Speak"), Sent.Verb, kSpeak);
        TestTrue(TEXT("commit echoes bench guard, exact option and revision"), Sent.Speech.member=="bench" && Sent.Speech.id=="ask" && Sent.Speech.revision==9);
        ++Sends;
    };
    Play->PressVerb(kSpeak); auto Panel=Play->BuildPanel();
    TestTrue(TEXT("multiple Say declarations retain one enabled button"),Panel.Verbs.Num()==2 && Panel.Verbs[0].Verb==kSpeak && Panel.Verbs[0].bEnabled && Panel.Verbs[0].Reason.IsEmpty());
    TestTrue(TEXT("two Guard rows, distinct IDs, neither secret nor off-board adds a target"),Panel.TargetRows==TArray<FRpgTargetRow>{{TEXT("door"),TEXT("Guard")},{TEXT("bench"),TEXT("Guard")}});
    Play->SelectTarget(TEXT("door")); auto Lines=Play->BuildPanel().Choices;
    const FRpgLineChoice Door{TEXT("door"),TEXT("ask"),TEXT("Who's there?"),7,true};
    TestTrue(TEXT("menu selects only the door guard's offered line"),Lines==TArray<FRpgLineChoice>{Door});
    Play->ClickFigure(TEXT("bench")); Play->ChooseLine(Door);
    const FRpgLineChoice Bench{TEXT("bench"),TEXT("ask"),TEXT("How long?"),9,true};
    TestTrue(TEXT("board selects the other Guard by ID"),Play->BuildPanel().Choices==TArray<FRpgLineChoice>{Bench});
    Play->State->Afforded_.declarations.back().lines.push_back({"bench","reserve","Waiting line",10,false,true});
    auto WithPending = Play->BuildPanel().Choices;
    TestTrue(TEXT("pending is visible but cannot send"),WithPending.Num()==2 && !WithPending.Last().bEnabled);
    if (WithPending.Num()==2) Play->ChooseLine(WithPending.Last());
    Play->CancelSelection(); Play->OpenReply(TEXT("lost"));
    TestEqual(TEXT("no Reply to an undrawn speaker"),Play->ArmedVerb,0);
    auto& Offers=Play->State->Afforded_.declarations.back(); Offers.lines[2].enabled=false;
    Play->OpenReply(TEXT("bench")); TestEqual(TEXT("pending-only member cannot arm Reply"),Play->ArmedVerb,0);
    Offers.lines[2].enabled=true; Play->bActing=true; Play->OpenReply(TEXT("bench"));
    TestEqual(TEXT("busy seat cannot reply"),Play->ArmedVerb,0); Play->bActing=false;
    Play->OpenReply(TEXT("bench")); TestTrue(TEXT("Reply opens only the exact guard's current lines"),Play->BuildPanel().Choices==WithPending);
    auto Old=Bench; --Old.Revision; Play->ChooseLine(Old); TestEqual(TEXT("selection and stale clicks are local"),Sends,0);
    Offers.available=false; Play->ChooseLine(Bench);
    TestTrue(TEXT("withdrawal removes current lines and cannot dispatch"),Sends==0 && Play->BuildPanel().Choices.Num()==1 && !Play->BuildPanel().Choices[0].bEnabled);
    Offers.available=true;
    Play->ChooseLine(Bench); TestEqual(TEXT("only committing the current line dispatches"),Sends,1);
    World->DestroyWorld(false); return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTargetRingsTest, "RpgBoard.Say.RingsFollowSelection", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FTargetRingsTest::RunTest(const FString&)
{
    auto* World=UWorld::CreateWorld(EWorldType::Game,false); auto* Board=World->SpawnActor<ARpgBoard>();
    auto* Play=URpgPlay::Create(Board,Board,{},{},{}); Play->State=MakeShared<URpgPlay::FState,ESPMode::ThreadSafe>(FRpgTarget{}); Play->bReady=true;
    Play->State->Afforded_={1,{{"talk",kSpeak,0,true,{},{},{{"a","talk","Talk",5,true},{"b","talk","Talk",5,true}}}}};
    Board->PlaceFigure(TEXT("a"),ERpgSide::Npc,{1,0}); Board->PlaceFigure(TEXT("b"),ERpgSide::Npc,{-1,0});
    Play->PressVerb(kSpeak); TestTrue(TEXT("only both visible offers get rings"),Board->TargetRings.Num()==2);
    if (auto* Ring = Board->TargetRings.FindRef(TEXT("a")).Get())
    {
        TestFalse(TEXT("ring cannot intercept clicks"), Ring->GetActorEnableCollision());
        Board->Figures.FindRef(TEXT("a"))->SetActorLocation({123.,234.,50.}); Board->Tick(0.f);
        TestTrue(TEXT("ring follows displayed body, not destination"),FVector2D(Ring->GetActorLocation()).Equals({123.,234.},.01));
    }
    Play->FocusTarget(TEXT("a")); TestEqual(TEXT("focus locates a"),Board->BrightTargetRing,FString(TEXT("a")));
    Play->FocusTarget(TEXT("b")); Play->SelectTarget(TEXT("b")); Play->FocusTarget({});
    TestEqual(TEXT("selection survives leaving the row"),Board->BrightTargetRing,FString(TEXT("b")));
    Board->ShadowFigure(TEXT("b")); Play->PublishStatus(); TestFalse(TEXT("never ring a memory"),Board->TargetRings.Contains(TEXT("b")));
    TestTrue(TEXT("losing the figure withdraws its lines"),Play->BuildPanel().Choices.IsEmpty());
    Play->State->Afforded_.declarations.clear(); Play->PublishStatus();
    TestTrue(TEXT("withdrawn offer removes the live target's ring"),Board->TargetRings.IsEmpty());
    Play->CancelOrLeave(); TestTrue(TEXT("Escape exits targeting only"),!Play->ArmedVerb && !Play->bLeaving);
    World->DestroyWorld(false); return !HasAnyErrors();
}

RPG_PANEL_TEST(FRpgPanelEndTest, "EndTurnOfferedOnlyWhenAfforded")
bool FRpgPanelEndTest::RunTest(const FString& Parameters)
{
    rpgwire::Afforded Offer{2, {{"a", 1, 0, true, {}}, {"e", 3, 0, true, {}}}};
    auto Panel = MakePanel(Offer, TEXT("alice"), TEXT("alice"), {}, {});
    TestTrue(TEXT("offered End Turn enabled"), Panel.Verbs.Num() == 2 && Panel.Verbs.Last().bEnabled);
    Offer.declarations.back() = {{}, 3, 0, false, "engine says no"};
    Panel = MakePanel(Offer, TEXT("alice"), TEXT("alice"), {}, {});
    TestTrue(TEXT("withheld End Turn preserves why"), Panel.Verbs.Num() == 2 && !Panel.Verbs.Last().bEnabled && Panel.Verbs.Last().Reason == TEXT("engine says no"));
    return !HasAnyErrors();
}

RPG_PANEL_TEST(FRpgPanelWhyTest, "WithheldVerbIsGreyedWithTheEnginesWhy")
bool FRpgPanelWhyTest::RunTest(const FString& Parameters)
{
    const auto Panel = MakePanel({1, {{{}, 1, 0, false, "no target"}}}, TEXT("alice"), TEXT("alice"), {}, {});
    TestTrue(TEXT("withheld attack shows engine words"), Panel.Verbs.Num() == 2 && !Panel.Verbs[0].bEnabled && Panel.Verbs[0].Reason == TEXT("no target"));
    return !HasAnyErrors();
}

RPG_PANEL_TEST(FRpgPanelOmittedTest, "OmittedVerbIsNotAButton")
bool FRpgPanelOmittedTest::RunTest(const FString& Parameters)
{
    const auto Panel = MakePanel({1, {{"a", 1, 0, true, {}}}}, TEXT("alice"), TEXT("alice"), {}, {});
    TestTrue(TEXT("only attack and commit slot"), Panel.Verbs.Num() == 2 && Panel.Verbs[0].Label == TEXT("Attack") && Panel.Verbs[1].Label == TEXT("Wait"));
    return !HasAnyErrors();
}

RPG_PANEL_TEST(FRpgPanelCommitTest, "CommitSlotIsWaitOnTheWorldClockAndEndTurnOnTheTurnClock")
bool FRpgPanelCommitTest::RunTest(const FString& Parameters)
{
    const FString Me = TEXT("alice");
    auto Panel = MakePanel({1, {}}, Me, Me, {}, {});
    TestTrue(TEXT("world clock offers Wait without standing"), Panel.Verbs.Num() == 1 && Panel.Verbs[0].Label == TEXT("Wait") && Panel.Verbs[0].bEnabled);
    Panel = MakePanel({1, {}}, Me, Me, {{Me, 2}}, {});
    TestTrue(TEXT("engine owns the downed refusal"), Panel.Verbs.Num() == 1 && Panel.Verbs[0].bEnabled);
    Panel = MakePanel({2, {{"e", 3, 0, true, {}}}}, Me, Me, {}, {});
    TestTrue(TEXT("turn clock offers End Turn"), Panel.Verbs.Num() == 1 && Panel.Verbs[0].Label == TEXT("End Turn") && Panel.Verbs[0].bEnabled);
    Panel = MakePanel({2, {}}, TEXT("pedlar"), Me, {}, {});
    TestTrue(TEXT("other turn retains the disabled slot"), Panel.Verbs.Num() == 1 && !Panel.Verbs[0].bEnabled && Panel.Verbs[0].Reason == TEXT("not your turn — pedlar acts"));
    return !HasAnyErrors();
}

RPG_PANEL_TEST(FRpgPanelAttackTest, "AttackArmsThenClickSwings")
bool FRpgPanelAttackTest::RunTest(const FString& Parameters)
{
    auto* World = UWorld::CreateWorld(EWorldType::Game,false);
    auto* Board = World->SpawnActor<ARpgBoard>();
    auto* Play = URpgPlay::Create(Board, Board, {}, {}, {});
    Play->bReady = true;
    const FString Member = TEXT("pedlar");
    Board->PlaceFigure(Member,ERpgSide::Npc,{1,0});
    Board->PlaceFigure(TEXT("far"),ERpgSide::Npc,{2,0});
    Play->State = MakeShared<URpgPlay::FState, ESPMode::ThreadSafe>(FRpgTarget{});
    Play->State->Afforded_ = {1, {{"a", 1, 0, true, {}}}};
    auto& Attack = Play->State->Afforded_.declarations[0];
    Attack.targets = {{"pedlar",{},true},{"far","Out of reach",false}};
    Attack.details.emplace_back("Reach","5 ft");
    rpgwire::ActionEffect effect; effect.id="e"; effect.name="Sneak Attack"; effect.state=3;
    Attack.effects.push_back(effect); Attack.targets[0].answers.push_back({"e","Another enemy is beside the target","+1d6 damage",1});
    int32 Swings = 0;
    Play->TestAct = [&](const URpgPlay::FAct& Sent) { if (Sent.Verb == 1 && Sent.Member == Member && Sent.Selector == "a") ++Swings; };
    Play->PressVerb(1);
    TestEqual(TEXT("arm attack without swinging"), Play->ArmedVerb, 1);
    TestEqual(TEXT("both drawn candidates are inspectable"),Play->BuildPanel().TargetRows.Num(),2);
    Play->FocusTarget(Member);
    TestTrue(TEXT("current target's bonus and base reach shown"),Play->BuildPanel().CompactText().Contains(TEXT("+1d6 damage")) && Play->BuildPanel().CompactText().Contains(TEXT("5 ft")));
    Play->FocusTarget(TEXT("far"));
    TestTrue(TEXT("refusal replaces bonus"),Play->BuildPanel().CompactText().Contains(TEXT("Out of reach")) && !Play->BuildPanel().CompactText().Contains(TEXT("+1d6 damage")));
    Attack.effects[0].state=0; Attack.effects[0].participation=0;
    const auto Missing=Play->BuildPanel().CompactText();
    TestTrue(TEXT("unspecified is not a rule refusal"), Missing.Contains(TEXT("Unknown effect state")) && Missing.Contains(TEXT("Unknown participation")) && !Missing.Contains(TEXT("Unavailable")));
    Attack.effects[0].state=4; Attack.effects[0].participation=1;
    TestTrue(TEXT("engine can explicitly answer unavailable"), Play->BuildPanel().CompactText().Contains(TEXT("Unavailable")) && !Play->BuildPanel().CompactText().Contains(TEXT("Unknown")));
    Play->SelectTarget(Member,TEXT("stale-weapon"));
    Play->ClickFigure(TEXT("far")); TestEqual(TEXT("refused click remains armed"),Play->ArmedVerb,1);
    TestEqual(TEXT("not sent before target"), Swings, 0);
    Play->ClickFigure(Member);
    TestEqual(TEXT("dispatched exactly one Attack for the target"), Swings, 1);
    TestEqual(TEXT("selection consumed"), Play->ArmedVerb, 0);
    World->DestroyWorld(false);
    return !HasAnyErrors();
}

RPG_PANEL_TEST(FPinnedInspectionTest,"PinnedInspectionFollowsItsOfferNotThePointer")
bool FPinnedInspectionTest::RunTest(const FString&)
{
    auto* World=UWorld::CreateWorld(EWorldType::Game,false); auto* Board=World->SpawnActor<ARpgBoard>();
    auto* Play=URpgPlay::Create(Board,Board,{},{},{}); Play->State=MakeShared<URpgPlay::FState,ESPMode::ThreadSafe>(FRpgTarget{}); Play->bReady=true;
    Play->State->Identities={{"a",{},"Guard"},{"b",{},"Guard"}};
    Board->PlaceFigure(TEXT("a"),ERpgSide::Npc,{1,0}); Board->PlaceFigure(TEXT("b"),ERpgSide::Npc,{-1,0});
    // Both weapons offer Guard A. Put the decoy first: matching on verb or member alone is wrong.
    auto& Offers=Play->State->Afforded_.declarations;
    auto& Other=Offers.emplace_back(); Other.id="weapon2"; Other.attackName="Other weapon"; Other.verb=1; Other.available=true;
    Other.targets={{"a",{},true}};
    auto& Attack=Offers.emplace_back(); Attack.id="weapon1"; Attack.verb=1; Attack.available=true;
    Attack.description="Strike in reach"; Attack.targets={{"a",{},true},{"b","too far",false}};
    rpgwire::ActionEffect Effect; Effect.id="feature"; Effect.name="Opening"; Effect.description="Explains the opportunity"; Effect.benefit="+1d6";
    Attack.effects={Effect}; Attack.targets[1].answers={{"feature","alone",{},3}};
    int sends=0; Play->TestAct=[&](const auto&){++sends;};
    Play->PressVerb(1,TEXT("weapon1")); Play->FocusTarget(TEXT("a")); Play->PinInspection(); Play->FocusTarget(TEXT("b"));
    auto panel=Play->BuildPanel();
    TestTrue(TEXT("compact B, detailed A despite same name"),panel.CompactText().Contains(TEXT("too far")) && !panel.CompactText().Contains(TEXT("+1d6")) && panel.DetailsText().Contains(TEXT("+1d6")) && panel.DetailsText().Contains(TEXT("Explains the opportunity")));
    TestFalse(TEXT("first weapon offering A cannot replace the pinned weapon"),panel.DetailsText().Contains(TEXT("Other weapon")));
    Attack.available=false; Attack.why="not your turn";
    panel=Play->BuildPanel(); TestTrue(TEXT("weapon refusal overrides an available candidate"),panel.PinnedInfo && !panel.PinnedInfo->bAvailable && panel.DetailsText().Contains(TEXT("not your turn")));
    Attack.available=true; Attack.why.clear();
    Attack.targets[0].answers={{"feature","no longer applies",{},2}};
    panel=Play->BuildPanel(); TestTrue(TEXT("pinned A updates without cached benefit"),panel.DetailsText().Contains(TEXT("no longer applies")) && !panel.DetailsText().Contains(TEXT("+1d6")));
    Attack.targets.erase(Attack.targets.begin()); panel=Play->BuildPanel();
    TestTrue(TEXT("withdrawn A never substituted by B"),panel.DetailsText().Contains(TEXT("no longer current")) && !panel.DetailsText().Contains(TEXT("too far")));
    Play->CancelOrLeave(); TestTrue(TEXT("Escape only closes details"),Play->BuildPanel().DetailsText().IsEmpty() && Play->ArmedVerb==1 && !Play->bLeaving);
    Play->PinTarget(TEXT("withdrawn weapon"),TEXT("b")); TestFalse(TEXT("stale Pin button is inert"),Play->BuildPanel().bHasPin);
    Play->PinInspection(); TestTrue(TEXT("can pin B directly"),Play->BuildPanel().PinnedInfo.IsSet());
    Play->Retire(); TestFalse(TEXT("no pin survives seat retirement"),Play->State->Pinned.IsSet());
    TestEqual(TEXT("inspection sends no verb"),sends,0); World->DestroyWorld(false); return !HasAnyErrors();
}

RPG_PANEL_TEST(FRpgPanelStandingTest, "StandingListsFigures")
bool FRpgPanelStandingTest::RunTest(const FString& Parameters)
{
    auto* Play = NewObject<URpgPlay>();
    Play->State = MakeShared<URpgPlay::FState, ESPMode::ThreadSafe>(FRpgTarget{});
    Play->State->Standing.Add(TEXT("alice"), 1);
    Play->State->Standing.Add(TEXT("pedlar"), 2);
    const auto Model = Play->BuildPanel();
    TestEqual(TEXT("Alice up"), Model.Standing.FindRef(TEXT("alice")), 1);
    TestEqual(TEXT("pedlar downed"), Model.Standing.FindRef(TEXT("pedlar")), 2);
    return !HasAnyErrors();
}
RPG_PANEL_TEST(FRpgPanelWaitRefusedTest, "RefusedWaitShowsTheEnginesWords")
bool FRpgPanelWaitRefusedTest::RunTest(const FString& Parameters)
{
    const auto Panel = MakePanel({1, {}}, {}, TEXT("alice"), {}, {}, TEXT("member is in a fight"));
    return TestTrue(TEXT("Wait remains available with the exact refusal"), Panel.Verbs.Num() == 1 &&
        Panel.Verbs[0].bEnabled && Panel.Verbs[0].Reason == TEXT("member is in a fight"));
}

RPG_PANEL_TEST(FRpgPanelUnimplementedTest, "RowsWithoutAnInteractionAreNotButtons")
bool FRpgPanelUnimplementedTest::RunTest(const FString& Parameters)
{
    const auto Panel = MakePanel({1, {{"dodge", 4, 0, true, {}, "VERB_ACTIVATE"}, {"move", 2, 0, true, {}, "VERB_MOVE"}}}, {}, TEXT("alice"), {}, {});
    return TestTrue(TEXT("unsupported rows are diagnostic only"), Panel.Verbs.Num() == 1 &&
        Panel.Record.Contains(TEXT("Afford VERB_ACTIVATE: available")) && Panel.Record.Contains(TEXT("Afford VERB_MOVE: available")));
}
#undef RPG_PANEL_TEST
#endif
