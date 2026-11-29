#include "RpgPlay.h"
#include "RpgDescribe.h"

#include "Async/Async.h"
#include "Containers/StringConv.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "RpgManifest.h"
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
    constexpr int kEndTurn = 3;
    constexpr int kActivate = 4;
    constexpr int kSpeak = 10;
    constexpr int kMemberTarget = 2;

    bool SpeakEnabled(const rpgwire::SpeakOption& Option) { return Option.available && !Option.pending; }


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
        for (const auto& Declaration : Offered.declarations)
            if (Declaration.verb == kActivate)
                UE_LOG(LogRpgPlay, Display, TEXT("AFFORD activate %s enabled=%d"), *Read(Declaration.ability_name), int32(Declaration.available));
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
    rpgwire::Afforded Afforded_;
    FRoster Roster;
    std::vector<rpgwire::Member> Identities;
    TArray<FString> PendingJoins;
    TArray<FRpgWall> Walls;
    TMap<FString, TPair<FString, bool>> Words;
    TMap<FString, int32> Standing;
    bool bViewBusy = false;
    bool bViewPending = false;
    TArray<TPair<TArray<FString>, TArray<FString>>> OpeningSight;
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
    FString Arg, DeclarationId;
    rpgwire::SpeakOption Speech;
};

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
    return Play;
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
        std::vector<rpgwire::Member> Members;
        rpgwire::Atlas Atlas;
        rpgwire::Afforded Offered;
        std::string Error;
        if (!Session->Roster(Options.session, Options.member, &Members, &Error) ||
            !Session->Atlas(Options.session, Options.member, &Atlas, &Error) ||
            !Session->Afford(Options.session, Options.member, &Offered, &Error))
        {
            AsyncTask(ENamedThreads::GameThread, [Weak, Why = Read(Error)]
            {
                if (URpgPlay* Play = Weak.Get()) Play->FailJoin(Why);
            });
            return;
        }

        // The reader can start delivering before its constructor returns. The
        // readiness check waits for both this payload and the record's positions.
        auto Stream = MakeShared<rpgwire::RecordStream, ESPMode::ThreadSafe>(Options,
            [Weak](const rpgwire::RecordBeat& Beat)
            {
                AsyncTask(ENamedThreads::GameThread, [Weak, Name = Read(Beat.beat), Fields = Read(Beat.fields_json),
                    CausedBy = Read(Beat.act)]
                {
                    if (URpgPlay* Play = Weak.Get()) Play->AcceptBeat(Name, Fields, CausedBy);
                });
            },
            [Weak](const rpgwire::StreamEnd& End)
            {
                AsyncTask(ENamedThreads::GameThread, [Weak, Why = Read(End.message)]
                {
                    if (URpgPlay* Play = Weak.Get(); Play && !Play->bLeaving)
                    {
                        if (!Play->bReady) Play->FailJoin(Why);
                        else
                        {
                            Play->LastWords = Why;
                            Play->PublishStatus();
                        }
                    }
                });
            });
        AsyncTask(ENamedThreads::GameThread, [Weak, Session = MoveTemp(Session), Stream = MoveTemp(Stream),
            Members = MoveTemp(Members), Atlas = MoveTemp(Atlas), Offered = MoveTemp(Offered)]() mutable
        {
            URpgPlay* Play = Weak.Get();
            if (!Play || !Play->bJoining)
            {
                Async(EAsyncExecution::ThreadPool, [Stream] { Stream->Stop(); });
                return;
            }
            FState& Joined = *Play->State;
            Joined.Session = Session;
            Joined.Stream = Stream;
            Joined.Afforded_ = Offered;
            Joined.Start = FIntPoint(Atlas.start.first, Atlas.start.second);
            Joined.KnownCells = ReadCells(Atlas);
            Joined.Roster = ReadRoster(Members);
            Joined.Walls = ReadWalls(Atlas);
            ReportRoster(Joined.Roster);
            ReportFactions(Members);
            Joined.Identities = MoveTemp(Members);
            UE_LOG(LogRpgPlay, Display, TEXT("ATLAS cells=%d placed=%d"), Joined.KnownCells.Num(), static_cast<int32>(Atlas.placed.size()));
            Joined.Story = MakeShared<rpgwire::StoryReader, ESPMode::ThreadSafe>(*Session,
                Joined.Options.session, Joined.Options.member, Joined.Identities,
                [Weak](const rpgwire::Act& Event)
                {
                    AsyncTask(ENamedThreads::GameThread, [Weak, Act = Event]() mutable
                    {
                        URpgPlay* Owner = Weak.Get();
                        if (!Owner || !Owner->State || Owner->bLeaving) return;
                        // Use the current roster, including names newly admitted by sight.
                        const auto& Roster = Owner->State->Identities;
                        const auto* Subject = FindIdentity(Roster, Read(Act.subject));
                        const auto* Target = FindIdentity(Roster, Read(Act.target));
                        Act.subject_name = Subject ? Subject->name : std::string{};
                        Act.target_name = Target ? Target->name : std::string{};
                        FString Line = DescribeAct(Act, Owner->BuildPanel());
                        UE_LOG(LogRpgPlay, Display, TEXT("EVENTS act id=%s %s"), *Read(Act.id), *Line);
                        AppendEvent(Owner->Events, MoveTemp(Line));
                        if (Owner->bReady && Owner->OnPanel) Owner->OnPanel(Owner->BuildPanel());
                    });
                },
                [Weak]
                {
                    AsyncTask(ENamedThreads::GameThread, [Weak]
                    {
                        if (auto* Owner = Weak.Get(); Owner && Owner->State && !Owner->bLeaving)
                        {
                            UE_LOG(LogRpgPlay, Display, TEXT("EVENTS restarted"));
                            Owner->Events.Reset();
                            if (Owner->bReady && Owner->OnPanel) Owner->OnPanel(Owner->BuildPanel());
                        }
                    });
                });
            Play->bJoined = true;
            Play->TryReady();
        });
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

void URpgPlay::TryReady()
{
    if (!bJoining || !bJoined || !IsValid(Board)) return;
    for (const auto& Member : State->Roster)
    {
        if (!Board->CellOf(Member.Key)) return;
    }
    Board->BuildFloor(State->KnownCells, State->Start);
    Board->BuildWalls(State->Walls);
    Board->BuildGround();
    for (const auto& Member : State->Roster)
    {
        Board->PlaceFigure(Member.Key, Member.Value, *Board->CellOf(Member.Key), FindIdentity(State->Identities, Member.Key));
        ApplyCachedWord(Member.Key);
    }
    Board->SetFocus(Read(State->Options.member));
    SetActingFromTurn();
    Board->MoveMarkerTo(TurnMember);
    bJoining = false;
    bReady = true;
    for (const auto& Delta : State->OpeningSight) ApplySight(Delta.Key, Delta.Value);
    State->OpeningSight.Reset();
    RefreshView();
    RefreshBoard();
    ReportAfford(State->Afforded_);
    PublishStatus();
    if (OnReady) OnReady(true, FString());
}

void URpgPlay::AcceptBeat(const FString& Beat, const FString& Fields, const FString& CausedBy)
{
    if (bLeaving || (!bJoining && !bReady) || !IsValid(Board)) return;
    UE_LOG(LogRpgPlay, Display, TEXT("BEAT %s act=%s"), *Beat, *CausedBy);
    FString Line = Beat;
    TSharedPtr<FJsonObject> Payload;
    if (FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Fields), Payload) && Payload)
    {
        FString Member, Words, Cause;
        if (Payload->TryGetStringField(TEXT("member"), Member)) Line += TEXT(" ") + Member;
        if (Payload->TryGetStringField(TEXT("words"), Words) || Payload->TryGetStringField(TEXT("text"), Words)) Line += TEXT(": ") + Words;
        if (Beat == TEXT("stayed") && Payload->TryGetStringField(TEXT("cause"), Cause) && Cause == TEXT("encounter:intent:wait"))
            UE_LOG(LogRpgPlay, Display, TEXT("STAY %s cause=%s"), *Member, *Cause);
    }
    AddRecord(Line);
    if (Beat == TEXT("sighted"))
    {
        TArray<FString> Gained, Lost;
        if (ReadSighted(Fields, Read(State->Options.member), Gained, Lost))
        {
            if (bReady) ApplySight(Gained, Lost);
            else State->OpeningSight.Emplace(MoveTemp(Gained), MoveTemp(Lost));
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
        return Step.kind != FMotionStep::Kind::Turn && !Board->HasFigure(Step.member);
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
            if (bReady) PublishStatus();
            break;
        }
    }
    if (bReady)
    {
        Board->Enqueue(Steps);
        RefreshBoard();
        PublishStatus();
    }
    else TryReady();
}

void URpgPlay::ApplySight(const TArray<FString>& Gained, const TArray<FString>& Lost)
{
    for (const FString& Member : Lost)
    {
        State->PendingJoins.Remove(Member);
        if (!Board->HasFigure(Member)) continue;
        Board->ShadowFigure(Member);
        UE_LOG(LogRpgPlay, Display, TEXT("LOST %s"), *Member);
    }
    for (const FString& Member : Gained)
    {
        if (Board->HasFigure(Member)) continue;
        State->PendingJoins.AddUnique(Member);
        State->bReadRoster = true;
    }
    if (bReady && (!Gained.IsEmpty() || !Lost.IsEmpty())) RefreshView();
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
                bool Joined = false;
                const FString Observer = Read(Play->State->Options.member);
                for (const auto& Member : Roster)
                {
                    Play->Board->SetFigureSide(Member.Key, Member.Value);
                    const FIntPoint* Cell = Play->Board->CellOf(Member.Key);
                    if (!Cell || !Play->State->PendingJoins.Remove(Member.Key) || Play->Board->HasFigure(Member.Key)) continue;
                    UE_LOG(LogRpgPlay, Display, TEXT("SIGHT observer=%s gained=%s"), *Observer, *Member.Key);
                    Play->Board->PlaceFigure(Member.Key, Member.Value, *Cell, FindIdentity(Play->State->Identities, Member.Key));
                    if (Play->Board->HasFigure(Member.Key))
                    {
                        UE_LOG(LogRpgPlay, Display, TEXT("JOINED %s %d %d"), *Member.Key, Cell->X, Cell->Y);
                        Play->ApplyCachedWord(Member.Key);
                        Joined = true;
                    }
                }
                if (Joined && Play->OnFirstJoin)
                {
                    auto Callback = MoveTemp(Play->OnFirstJoin);
                    Play->OnFirstJoin = nullptr;
                    Callback();
                }
            }
            if (GotAtlas)
            {
                Play->Board->BuildFloor(Cells, Start);
                UE_LOG(LogRpgPlay, Display, TEXT("ATLAS cells=%d placed=%d"), Cells.Num(), static_cast<int32>(Placed));
                Play->Board->BuildWalls(Walls);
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

void URpgPlay::ApplyCachedWord(const FString& Member)
{
    if (const auto* Word = State->Words.Find(Member))
    {
        Board->SetFigureWord(Member, Word->Key);
        Board->SetFigureDowned(Member, Word->Value);
    }
}
void URpgPlay::RefreshView()
{
    if (!bReady || bLeaving || !State || !State->Session) return;
    if (State->bViewBusy) { State->bViewPending = true; return; }
    State->bViewBusy = true;
    const auto Active = State;
    const TWeakObjectPtr<URpgPlay> Weak(this);
    Async(EAsyncExecution::ThreadPool, [Weak, Active]
    {
        std::vector<rpgwire::Sighting> Sightings;
        std::string Error;
        const bool Ok = Active->Session->View(Active->Options.session, Active->Options.member, &Sightings, &Error);
        AsyncTask(ENamedThreads::GameThread, [Weak, Active, Ok, Sightings = MoveTemp(Sightings), Why = Read(Error)]
        {
            URpgPlay* Play = Weak.Get();
            if (!Play || Play->bLeaving || !IsValid(Play->Board)) return;
            if (Ok)
            {
                Active->Words.Reset();
                int32 Count = 0;
                for (const auto& Sighting : Sightings)
                {
                    const FString Id = Read(Sighting.id), Word = Read(Sighting.stance);
                    if (!Word.IsEmpty()) ++Count;
                    Active->Words.Add(Id, TPair<FString, bool>(Word, Sighting.standing == 2));
                    if (Sighting.standing && Sighting.has_position) Active->Standing.Add(Id, Sighting.standing);
                    if (!Sighting.has_position) Active->Standing.Remove(Id);
                    Play->ApplyCachedWord(Id);
                    if (!Active->bViewPending) Play->ApplySightingPosition(Id, Sighting.has_position);
                }
                UE_LOG(LogRpgPlay, Display, TEXT("VIEW sightings=%d words=%d"), static_cast<int32>(Sightings.size()), Count);
                Play->PublishStatus();
            }
            else { Play->LastWords = Why; Play->PublishStatus(); }
            Active->bViewBusy = false;
            if (Active->bViewPending) { Active->bViewPending = false; Play->RefreshView(); }
        });
    });
}

bool URpgPlay::CanAct(const TCHAR* Input) const
{
    if (bReady && !bActing && !bLeaving) return true;
    UE_LOG(LogRpgPlay, Display, TEXT("DROP %s"), Input);
    return false;
}

void URpgPlay::ClickCell(const FIntPoint& Cell)
{
    if (!CanAct(TEXT("click"))) return;
    if (ArmedVerb) return;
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
        if (IsValid(Board) && !Board->HasFigure(Member)) return;
        SpeakTarget = Member;
        PublishPanel();
        return;
    }
    if (ArmedVerb == kActivate && IsValid(Board) && !Board->HasFigure(Member)) return;
    FAct Request;
    Request.Verb = ArmedVerb == kActivate ? kActivate : kAttack;
    Request.DeclarationId = ArmedDeclaration;
    Request.Member = Member;
    Request.Arg = Member;
    CancelSelection();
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

void URpgPlay::PublishPanel()
{
    if (OnPanel && State && bReady) OnPanel(BuildPanel());
}

void URpgPlay::CancelSelection()
{
    const bool HadMenu = !SpeakTarget.IsEmpty();
    ArmedVerb = 0;
    ArmedDeclaration.Reset();
    SpeakTarget.Reset();
    if (HadMenu) PublishPanel();
}

void URpgPlay::CancelOrLeave() { if (ArmedVerb) CancelSelection(); else Leave(); }

void URpgPlay::PressVerb(const FString& DeclarationId)
{
    if (!CanAct(TEXT("verb")) || DeclarationId.IsEmpty()) return;
    const auto Panel = BuildPanel();
    const auto* Found = Panel.Verbs.FindByPredicate([&](const auto& Row) {
        return Row.bEnabled && Row.DeclarationId.Equals(DeclarationId, ESearchCase::CaseSensitive);
    });
    if (!Found) return;
    CancelSelection();
    if (Found->Verb == WaitVerb) { Wait(); return; }
    if (Found->Kind == ERpgVerbKind::Attack || Found->Kind == ERpgVerbKind::Speak || Found->bNeedsTarget)
    {
        ArmedVerb = Found->Verb;
        ArmedDeclaration = DeclarationId;
        if (ArmedVerb == kAttack) UE_LOG(LogRpgPlay, Display, TEXT("ARM attack"));
        return;
    }
    FAct Request;
    Request.Verb = Found->Verb;
    Request.DeclarationId = DeclarationId;
    Act(MoveTemp(Request));
}

void URpgPlay::PressOption(const FString& OptionId)
{
    if (!CanAct(TEXT("option")) || ArmedVerb != kSpeak || SpeakTarget.IsEmpty()) return;
    const auto Id = Wire(ArmedDeclaration), Target = Wire(SpeakTarget), OptionKey = Wire(OptionId);
    for (const auto& Row : State->Afforded_.declarations)
    {
        if (Row.id != Id || !Row.available) continue;
        for (const auto& Option : Row.speak_options)
        {
            if (Option.is_prop || Option.target != Target || Option.option_id != OptionKey || !SpeakEnabled(Option)) continue;
            FAct Request;
            Request.Verb = kSpeak;
            Request.DeclarationId = ArmedDeclaration;
            Request.Speech = Option;
            CancelSelection();
            Act(MoveTemp(Request));
            return;
        }
    }
}

void URpgPlay::DebugPressVerb(const FString& Label)
{
    const auto Panel = BuildPanel();
    const FString Wanted = Label == TEXT("end-turn") ? FString(TEXT("End Turn")) : Label;
    if (const auto* Found = Panel.Verbs.FindByPredicate([&](const auto& Row) { return Row.Label.Equals(Wanted, ESearchCase::IgnoreCase); }))
        PressVerb(Found->DeclarationId);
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
    bActing = true;
    const TCHAR* Verb = Request.Verb == kAttack ? TEXT("attack") : Request.Verb == kMove ? TEXT("move") :
        Request.Verb == kActivate ? TEXT("activate") : Request.Verb == kSpeak ? TEXT("speak") :
        Request.Verb == WaitVerb ? TEXT("wait") : TEXT("end-turn");
    const FString Actor = Read(State->Options.member);
    const auto Declaration = Request.DeclarationId.IsEmpty() ? rpgwire::DeclarationFor(State->Afforded_, Request.Verb) : Wire(Request.DeclarationId);
    if (Request.Verb == kActivate)
    {
        for (const auto& Row : State->Afforded_.declarations)
            if (Row.id == Declaration) UE_LOG(LogRpgPlay, Display, TEXT("VERB activate %s %s"), *Read(Row.ability_name), *Request.DeclarationId);
    }
    else if (Request.Verb == kSpeak)
    {
        UE_LOG(LogRpgPlay, Display, TEXT("VERB speak %s %s"), *Read(Request.Speech.target), *Read(Request.Speech.option_id));
    }
    else
    {
        UE_LOG(LogRpgPlay, Display, TEXT("VERB %s %s%s"), Verb, *Actor,
            *(Request.Arg.IsEmpty() ? FString() : TEXT(" ") + Request.Arg));
    }
    const TWeakObjectPtr<URpgPlay> Weak(this);
    const TSharedPtr<FState, ESPMode::ThreadSafe> Active = State;
    Async(EAsyncExecution::ThreadPool, [Weak, Active, Request = MoveTemp(Request), Declaration, Verb]
    {
        const auto& Options = Active->Options;
        auto& Session = *Active->Session;
        std::string Error;
        std::string Words;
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
        }
        else if (Request.Verb == kActivate)
            Ok = Session.Activate(Options.session, Options.member, Declaration, Wire(Request.Member), &Error);
        else if (Request.Verb == kSpeak)
            Ok = Session.Speak(Options.session, Options.member, Request.Speech, &Error);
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
        AsyncTask(ENamedThreads::GameThread, [Weak, Verb, Ok, bWait, Refreshed, Offered = MoveTemp(Offered),
            Last = Read(Words), RefreshWhy = Read(AffordError)]
        {
            URpgPlay* Play = Weak.Get();
            if (!Play) return;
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
    bLeaving = true;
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

void URpgPlay::PublishStatus() const
{
    ReportStatus();
    if (OnStatus) OnStatus(StatusLine(TurnMember, State && State->Afforded_.clock == 2, LastWords));
    if (OnPanel && State && bReady) OnPanel(BuildPanel());
}

void URpgPlay::BeginDestroy()
{
    if (State && State->Story) State->Story->Stop();
    if (!bLeaving && State && State->Stream)
    {
        Async(EAsyncExecution::ThreadPool, [Stream = State->Stream] { Stream->Stop(); });
    }
    Super::BeginDestroy();
}

void URpgPlay::ApplySightingPosition(const FString& Member, bool bHasPosition)
{
    if (!bHasPosition) Board->ClearShadow(Member);
}

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRpgShadowSightingTest, "RpgClient.RpgBoard.Native.ShadowClearedByNoPositionSighting", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRpgShadowSightingTest::RunTest(const FString& Parameters)
{
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
    auto* Board = World->SpawnActor<ARpgBoard>();
    auto* Play = URpgPlay::Create(Board, Board, {}, {}, {});
    const FString Member = TEXT("shadow-test");
    Board->PlaceFigure(Member, ERpgSide::Npc, FIntPoint(1, 1));
    Board->ShadowFigure(Member);
    Play->ApplySightingPosition(Member, true);
    TestTrue(TEXT("a sighting with a position retains the shadow until gain"), Board->HasShadow(Member));
    Play->ApplySightingPosition(Member, false);
    TestFalse(TEXT("no position clears the shadow"), Board->HasShadow(Member));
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
    Board->PlaceFigure(Member, ERpgSide::Npc, FIntPoint(1, 1));
    Play->AcceptBeat(TEXT("joined_at"), TEXT("{\"cell\":{\"x\":1,\"y\":1},\"member\":\"shadow-test\"}"), TEXT("fixture"));
    Board->ShadowFigure(Member);
    const FIntPoint* Cell = Board->CellOf(Member);
    TestTrue(TEXT("shadow has a recorded cell at (1,1)"), Cell && *Cell == FIntPoint(1, 1));
    Play->AcceptBeat(TEXT("cells_revealed"), TEXT("{\"scenery\":[{\"x\":1,\"y\":1}]}"), TEXT("fixture"));
    TestTrue(TEXT("layout is not a current sighting"), Board->HasShadow(Member));
    World->DestroyWorld(false);
    return !HasAnyErrors();
}
#endif

namespace
{
    FRpgPanelModel MakePanel(const rpgwire::Afforded& Offer, const FString& Acting, const FString& Me,
        const TMap<FString, int32>& Standing, const TArray<FString>& Record, const FString& WaitReason = {})
    {
        FRpgPanelModel Model{Acting, Acting == Me, Offer.clock, {}, Standing, Record, {}, {}};
        FRpgVerbButton End{kEndTurn, TEXT("End Turn"), false, {}, true};
        if (!Model.bMyTurn && !Acting.IsEmpty()) End.Reason = TEXT("not your turn — ") + Acting + TEXT(" acts");
        for (const auto& Row : Offer.declarations)
        {
            const FString Why = Row.available ? FString() : Read(Row.why);
            switch (Row.verb)
            {
            case kAttack: Model.Verbs.Add({kAttack, TEXT("Attack"), Row.available, Why, false, Read(Row.id), ERpgVerbKind::Attack, true}); break;
            case kActivate: Model.Verbs.Add({kActivate, Read(Row.ability_name), Row.available, Why, false, Read(Row.id),
                ERpgVerbKind::Activate, Row.target_kind == kMemberTarget}); break;
            case kSpeak: Model.Verbs.Add({kSpeak, TEXT("Say"), Row.available || !Row.speak_options.empty(), Why, false, Read(Row.id), ERpgVerbKind::Speak, true}); break;
            case kEndTurn: End = {kEndTurn, TEXT("End Turn"), Row.available, Why, true, Read(Row.id)}; break;
            default:
#if !UE_BUILD_SHIPPING
                Model.Record.Add(TEXT("Afford ") + Read(Row.verb_name) + TEXT(": ") + (Row.available ? TEXT("available") : TEXT("withheld: ") + Why));
#endif
                break;
            }
        }
        if (Offer.clock == 1) Model.Verbs.Add({URpgPlay::WaitVerb, TEXT("Wait"), true, WaitReason, true, TEXT(":local-wait")});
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

FRpgPanelModel URpgPlay::BuildPanel() const
{
    if (!State) return {};
    auto Model = MakePanel(State->Afforded_, TurnMember, Read(State->Options.member), State->Standing, Record, WaitReason);
    Model.Events = Events;
    if (ArmedVerb == kSpeak && !SpeakTarget.IsEmpty())
    {
        const auto Id = Wire(ArmedDeclaration), Target = Wire(SpeakTarget);
        for (const auto& Row : State->Afforded_.declarations)
        {
            if (Row.id != Id) continue;
            for (const auto& Option : Row.speak_options)
                if (!Option.is_prop && Option.target == Target)
                    Model.Options.Add({Read(Option.option_id), Read(Option.line.empty() ? Option.option_id : Option.line),
                                       Row.available && SpeakEnabled(Option)});
            break;
        }
    }
    return Model;
}

#if WITH_DEV_AUTOMATION_TESTS
#define RPG_PANEL_TEST(Class, Name) \
    IMPLEMENT_SIMPLE_AUTOMATION_TEST(Class, "RpgClient.RpgBoard.Panel." Name, \
        EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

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
    auto* Play = NewObject<URpgPlay>();
    Play->bReady = true;
    const FString Member = TEXT("pedlar");
    Play->State = MakeShared<URpgPlay::FState, ESPMode::ThreadSafe>(FRpgTarget{});
    Play->State->Afforded_ = {1, {{"a", 1, 0, true, {}}}};
    int32 Swings = 0;
    Play->TestAct = [&](const URpgPlay::FAct& Act) { if (Act.Verb == 1 && Act.Member == Member) ++Swings; };
    Play->PressVerb(TEXT("a"));
    TestEqual(TEXT("arm attack without swinging"), Play->ArmedVerb, 1);
    TestEqual(TEXT("not sent before target"), Swings, 0);
    Play->ClickFigure(Member);
    TestEqual(TEXT("dispatched exactly one Attack for the target"), Swings, 1);
    TestEqual(TEXT("selection consumed"), Play->ArmedVerb, 0);
    return !HasAnyErrors();
}

RPG_PANEL_TEST(FRpgPanelActivateOffersTest, "RendersEveryActivateRowTheEngineAffords")
bool FRpgPanelActivateOffersTest::RunTest(const FString& Parameters)
{
    auto* Play = NewObject<URpgPlay>();
    Play->bReady = true;
    Play->State = MakeShared<URpgPlay::FState, ESPMode::ThreadSafe>(FRpgTarget{});
    auto& Offer = Play->State->Afforded_;
    Offer.clock = 1;
    for (int32 Index = 0; Index < 6; ++Index)
    {
        rpgwire::Declaration Row;
        Row.id = std::to_string(Index);
        Row.verb = 4;
        Row.available = Index != 0;
        Row.why = "engine says no";
        Row.ability_name = "Ability " + Row.id;
        Offer.declarations.push_back(Row);
        if (Index < 4) continue;
        const auto Model = Play->BuildPanel();
        TestEqual(TEXT("one button per supplied row plus commit"), Model.Verbs.Num(), Index + 2);
        if (!Model.Verbs.IsValidIndex(Index)) return false;
        TestEqual(TEXT("distinct selector"), Model.Verbs[Index].DeclarationId, Read(Row.id));
        TestEqual(TEXT("provider label"), Model.Verbs[Index].Label, Read(Row.ability_name));
        TestFalse(TEXT("withheld"), Model.Verbs[0].bEnabled);
        TestEqual(TEXT("provider why"), Model.Verbs[0].Reason, FString(TEXT("engine says no")));
    }
    FString Sent;
    Play->TestAct = [&](const URpgPlay::FAct& Request) { Sent = Request.DeclarationId; };
    Play->PressVerb(TEXT("5"));
    TestEqual(TEXT("dispatch retains exact second selector"), Sent, FString(TEXT("5")));
    return !HasAnyErrors();
}

RPG_PANEL_TEST(FRpgPanelHelpTest, "HelpAsksForATargetTheOthersDoNot")
bool FRpgPanelHelpTest::RunTest(const FString& Parameters)
{
    auto* Play = NewObject<URpgPlay>();
    Play->bReady = true;
    Play->State = MakeShared<URpgPlay::FState, ESPMode::ThreadSafe>(FRpgTarget{});
    auto& Offer = Play->State->Afforded_;
    Offer = {1, {{"help", 4, 0, true, {}}, {"dodge", 4, 0, true, {}}}};
    Offer.declarations[0].target_kind = 2;
    Offer.declarations[1].target_kind = 1;
    TArray<FString> Sent;
    Play->TestAct = [&](const URpgPlay::FAct& Act) { Sent.Add(Act.DeclarationId + TEXT(":") + Act.Member); };
    Play->PressVerb(TEXT("help"));
    TestEqual(TEXT("waits for member"), Sent.Num(), 0);
    Play->ClickFigure(TEXT("ally"));
    Play->PressVerb(TEXT("dodge"));
    TestTrue(TEXT("target only on Help"), Sent == TArray<FString>{TEXT("help:ally"), TEXT("dodge:")});
    return !HasAnyErrors();
}

RPG_PANEL_TEST(FRpgPanelSpeakTest, "SayArmsATargetThenShowsTheEnginesOptions")
bool FRpgPanelSpeakTest::RunTest(const FString& Parameters)
{
    auto* Play = NewObject<URpgPlay>();
    Play->bReady = true;
    Play->State = MakeShared<URpgPlay::FState, ESPMode::ThreadSafe>(FRpgTarget{});
    auto& Offer = Play->State->Afforded_;
    Offer = {1, {{"say", 10, 0, true, {}}}};
    Offer.declarations[0].speak_options = {{"pedlar", "tonight", "What's the bustle?", 7, false, true, false},
                                           {"other", "else", "Elsewhere", 8, false, true, false}};
    Play->PressVerb(TEXT("say"));
    TestEqual(TEXT("no options before target"), Play->BuildPanel().Options.Num(), 0);
    Play->ClickFigure(TEXT("pedlar"));
    const auto Model = Play->BuildPanel();
    if (!TestEqual(TEXT("only that member's options"), Model.Options.Num(), 1)) return false;
    TestEqual(TEXT("authored label"), Model.Options[0].Label, FString(TEXT("What's the bustle?")));
    TestEqual(TEXT("option selector"), Model.Options[0].Id, FString(TEXT("tonight")));
    return !HasAnyErrors();
}

RPG_PANEL_TEST(FRpgPanelRevisionTest, "SpeakEchoesTheOptionsRevision")
bool FRpgPanelRevisionTest::RunTest(const FString& Parameters)
{
    auto* Play = NewObject<URpgPlay>();
    Play->bReady = true;
    Play->State = MakeShared<URpgPlay::FState, ESPMode::ThreadSafe>(FRpgTarget{});
    Play->State->Afforded_ = {1, {{"say", 10, 0, true, {}}}};
    Play->State->Afforded_.declarations[0].speak_options = {{"guard", "reply", "My reply", 42, false, true, false}};
    int32 Sent = 0;
    const auto StubAccepts = [](const rpgwire::SpeakOption& Option) {
        return Option.revision == 42 && Option.option_id == "reply" && Option.target == "guard";
    };
    TestFalse(TEXT("zero is refused"), StubAccepts({"guard", "reply", "", 0}));
    TestFalse(TEXT("stale is refused"), StubAccepts({"guard", "reply", "", 41}));
    Play->TestAct = [&](const URpgPlay::FAct& Act) {
        ++Sent;
        TestTrue(TEXT("stub accepts only the offered tuple including exact revision"), StubAccepts(Act.Speech));
    };
    Play->PressVerb(TEXT("say"));
    Play->ClickFigure(TEXT("guard"));
    Play->PressOption(TEXT("unoffered"));
    TestEqual(TEXT("an unoffered selector never sends"), Sent, 0);
    Play->PressOption(TEXT("reply"));
    TestEqual(TEXT("only the offered option is sent"), Sent, 1);
    return !HasAnyErrors();
}

RPG_PANEL_TEST(FRpgPanelPendingTest, "PendingOptionsAreShownNotSent")
bool FRpgPanelPendingTest::RunTest(const FString& Parameters)
{
    auto* Play = NewObject<URpgPlay>();
    Play->bReady = true;
    Play->State = MakeShared<URpgPlay::FState, ESPMode::ThreadSafe>(FRpgTarget{});
    Play->State->Afforded_ = {1, {{"say", 10, 0, false, "no available option"}}};
    Play->State->Afforded_.declarations[0].speak_options = {{"guard", "reply", "My reply", 42, false, true, true}};
    int32 Sent = 0;
    Play->TestAct = [&](const URpgPlay::FAct&) { ++Sent; };
    Play->PressVerb(TEXT("say"));
    Play->ClickFigure(TEXT("guard"));
    for (bool Available : {false, true})
    {
        Play->State->Afforded_.declarations[0].available = Available;
        const auto Model = Play->BuildPanel();
        TestTrue(TEXT("pending shown disabled even when Say is available"), Model.Options.Num() == 1 && !Model.Options[0].bEnabled);
        Play->PressOption(TEXT("reply"));
        TestEqual(TEXT("pending never sent"), Sent, 0);
    }
    return !HasAnyErrors();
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
    const auto Panel = MakePanel({1, {{"move", 2, 0, true, {}, "VERB_MOVE"}}}, {}, TEXT("alice"), {}, {});
    return TestTrue(TEXT("unsupported rows are diagnostic only"), Panel.Verbs.Num() == 1 &&
        Panel.Record.Contains(TEXT("Afford VERB_MOVE: available")));
}
#undef RPG_PANEL_TEST
#endif
