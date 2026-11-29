#include "RpgLobbyModel.h"

#include "Async/Async.h"
#include "HAL/PlatformApplicationMisc.h"
#include "RpgLobby.h"

namespace
{
    FString Text(const std::string& Input) { return UTF8_TO_TCHAR(Input.c_str()); }
    std::string Bytes(const FString& Input) { return TCHAR_TO_UTF8(*Input); }
    FRpgLobbyCharacter CharacterOf(const rpgwire::Character& Item)
    {
        return {Text(Item.id), Text(Item.name), Text(Item.class_ref), Text(Item.race_ref), Item.level};
    }
    TArray<FRpgLobbyOption> OptionsOf(const std::vector<rpgwire::CharacterOptions::Item>& Options)
    {
        TArray<FRpgLobbyOption> Out;
        for (const auto& Option : Options) Out.Add({Text(Option.ref), Text(Option.name)});
        return Out;
    }
}

struct URpgLobby::FWire
{
    explicit FWire(const FRpgTarget& Target) : Client({Bytes(Target.Address), Bytes(Target.Player)}) {}
    rpgwire::Lobby Client;
    TSharedPtr<grpc::ClientContext, ESPMode::ThreadSafe> Stream;
};

FString FRpgLobbyModel::StartRefusal() const
{
    if (Host.IsEmpty() || Player != Host) return TEXT("only the host can start the encounter");
    if (!bStreaming || Members.IsEmpty()) return TEXT("Waiting for the party snapshot.");
    if (Members.ContainsByPredicate([](const FRpgLobbyMember& Item) { return !Item.bReady; }))
        return TEXT("not all members are ready");
    if (ChosenDungeon.IsEmpty()) return TEXT("Choose a dungeon.");
    return {};
}
TArray<FString> FRpgLobbyModel::DraftFields() const
{
    if (Draft.bValidationKnown) return Draft.Missing;
    return {TEXT("name"), TEXT("race"), TEXT("class"), TEXT("background")};
}

URpgLobby* URpgLobby::Create(UObject* Outer, FRpgTarget Target)
{
    auto* Out = NewObject<URpgLobby>(Outer);
    Out->Connection = MoveTemp(Target);
    Out->State.Player = Out->Connection.Player;
    Out->Wire = MakeShared<FWire, ESPMode::ThreadSafe>(Out->Connection);
    return Out;
}

void URpgLobby::Publish()
{
    if (!bClosed && OnLobby) OnLobby(State);
}

void URpgLobby::Run(FWork Work)
{
    if (State.bBusy || bClosed || !Wire) return;
    State.bBusy = true;
    State.Error.Reset();
    Publish();
    const TWeakObjectPtr<URpgLobby> Weak(this);
    Async(EAsyncExecution::ThreadPool, [Weak, Work = MoveTemp(Work)]() mutable {
        FApply Apply = Work();
        AsyncTask(ENamedThreads::GameThread, [Weak, Apply = MoveTemp(Apply)]() mutable {
            if (auto* Lobby = Weak.Get(); Lobby && !Lobby->bClosed)
            {
                Lobby->State.bBusy = false;
                Apply(*Lobby);
                Lobby->Publish();
            }
        });
    });
}

void URpgLobby::SetCharacters(TArray<FRpgLobbyCharacter> Characters)
{
    State.Screen = ERpgLobbyScreen::Characters;
    State.Characters = MoveTemp(Characters);
    UE_LOG(LogRpgPlay, Display, TEXT("LOBBY characters n=%d"), State.Characters.Num());
    Publish();
}

void URpgLobby::RefreshCharacters()
{
    Run([Handle = Wire]() -> FApply {
        std::vector<rpgwire::Character> Listed;
        std::string Error;
        Handle->Client.ListCharacters(Listed, Error);
        return [Listed = MoveTemp(Listed), Error = Text(Error)](URpgLobby& Self) {
            if (!Error.IsEmpty()) { Self.State.Error = Error; return; }
            TArray<FRpgLobbyCharacter> Characters;
            for (const auto& Item : Listed) Characters.Add(CharacterOf(Item));
            Self.SetCharacters(MoveTemp(Characters));
        };
    });
}

void URpgLobby::BeginCreate()
{
    if (State.Screen != ERpgLobbyScreen::Characters) return;
    Run([Handle = Wire]() -> FApply {
        std::string Id, Error, CatalogError;
        rpgwire::CharacterOptions Options;
        if (Handle->Client.CreateDraft(Id, Error)) Handle->Client.ListCharacterOptions(Options, CatalogError);
        return [Id = Text(Id), Error = Text(Error), Options = MoveTemp(Options)](URpgLobby& Self) {
            if (Id.IsEmpty()) { Self.State.Error = Error; return; }
            Self.State.Draft = {};
            Self.State.Draft.Id = Id;
            Self.State.Draft.Races = OptionsOf(Options.races);
            Self.State.Draft.Classes = OptionsOf(Options.classes);
            Self.State.Draft.Backgrounds = OptionsOf(Options.backgrounds);
            Self.State.Screen = ERpgLobbyScreen::Draft;
            UE_LOG(LogRpgPlay, Display, TEXT("LOBBY screen draft"));
            Self.ValidateDraft();
        };
    });
}

void URpgLobby::SetDraftField(FString FRpgLobbyDraft::* Field, FString Value)
{
    if (!State.bBusy && State.Screen == ERpgLobbyScreen::Draft) State.Draft.*Field = MoveTemp(Value);
}
void URpgLobby::SetDraftName(FString Value) { SetDraftField(&FRpgLobbyDraft::Name, MoveTemp(Value)); }
void URpgLobby::SetDraftRace(FString Value) { SetDraftField(&FRpgLobbyDraft::Race, MoveTemp(Value)); }
void URpgLobby::SetDraftClass(FString Value) { SetDraftField(&FRpgLobbyDraft::Class, MoveTemp(Value)); }
void URpgLobby::SetDraftBackground(FString Value) { SetDraftField(&FRpgLobbyDraft::Background, MoveTemp(Value)); }

void URpgLobby::ValidateDraft()
{
    if (State.Screen != ERpgLobbyScreen::Draft) return;
    Run([Handle = Wire, Id = Bytes(State.Draft.Id)]() -> FApply {
        rpgwire::DraftValidation Validation;
        std::string Error;
        const bool bKnown = Handle->Client.ValidateDraft(Id, Validation, Error);
        return [bKnown, Validation = MoveTemp(Validation), Error = Text(Error)](URpgLobby& Self) {
            Self.State.Draft.bValidationKnown = bKnown;
            Self.State.Draft.Missing.Reset();
            TArray<FString> Words;
            for (const auto& Field : Validation.missing)
            {
                FString Name = Text(Field);
                Name.RemoveFromStart(TEXT("VALIDATION_FIELD_"));
                Self.State.Draft.Missing.Add(Name.ToLower());
            }
            for (const auto& Word : Validation.words) Words.Add(Text(Word));
            Self.State.Error = bKnown ? FString::Join(Words, TEXT("\n")) : FString();
            if (!bKnown) UE_LOG(LogRpgPlay, Display, TEXT("LOBBY ValidateDraft unavailable: %s"), *Error);
            UE_LOG(LogRpgPlay, Display, TEXT("LOBBY draft missing=%s"),
                bKnown ? *FString::Join(Self.State.Draft.Missing, TEXT(",")) : TEXT("unknown"));
        };
    });
}

void URpgLobby::FinalizeDraft()
{
    if (State.Screen != ERpgLobbyScreen::Draft) return;
    Run([Handle = Wire, Draft = State.Draft]() -> FApply {
        auto& Client = Handle->Client;
        const auto Id = Bytes(Draft.Id);
        std::string Error;
        rpgwire::Character Created;
        const bool bSaved =
            (Draft.Name.IsEmpty() || Client.UpdateDraftName(Id, Bytes(Draft.Name), Error)) &&
            (Draft.Race.IsEmpty() || Client.UpdateDraftRace(Id, Bytes(Draft.Race), Error)) &&
            (Draft.Class.IsEmpty() || Client.UpdateDraftClass(Id, Bytes(Draft.Class), Error)) &&
            (Draft.Background.IsEmpty() || Client.UpdateDraftBackground(Id, Bytes(Draft.Background), Error)) &&
            Client.FinalizeDraft(Id, Created, Error);
        return [bSaved, Created = MoveTemp(Created), Words = Text(Error)](URpgLobby& Self) {
            if (!bSaved)
            {
                Self.State.Error = Words.IsEmpty() ? TEXT("The engine could not say why.") : Words;
                UE_LOG(LogRpgPlay, Display, TEXT("LOBBY draft refused %s"), *Self.State.Error);
                return;
            }
            Self.State.Draft = {};
            Self.State.Screen = ERpgLobbyScreen::Characters;
            Self.State.Characters.Add(CharacterOf(Created));
            UE_LOG(LogRpgPlay, Display, TEXT("LOBBY draft finalized %s"), *Text(Created.id));
            UE_LOG(LogRpgPlay, Display, TEXT("LOBBY screen character"));
            Self.RefreshCharacters();
        };
    });
}

void URpgLobby::PlayCharacter(FString Id)
{
    if (State.Screen != ERpgLobbyScreen::Characters ||
        !State.Characters.ContainsByPredicate([&Id](const auto& Item) { return Item.Id == Id; })) return;
    Run([Handle = Wire, Id = MoveTemp(Id)]() -> FApply {
        std::string Session, Error;
        Handle->Client.GetSeat(Bytes(Id), Session, Error);
        return [Id, Session = Text(Session), Error = Text(Error)](URpgLobby& Self) {
            if (!Error.IsEmpty()) { Self.State.Error = Error; return; }
            Self.State.SelectedCharacter = Id;
            Self.State.ResumeSession = Session;
            if (Session.IsEmpty())
            {
                Self.State.Screen = ERpgLobbyScreen::Entry;
                UE_LOG(LogRpgPlay, Display, TEXT("LOBBY screen entry"));
            }
        };
    });
}
void URpgLobby::Resume() { HandOff(State.ResumeSession); }

void URpgLobby::CreateLobby()
{
    if (State.Screen != ERpgLobbyScreen::Entry) return;
    Run([Handle = Wire, Selected = Bytes(State.SelectedCharacter)]() -> FApply {
        rpgwire::LobbyRoom Room;
        std::string Error;
        Handle->Client.CreateLobby(Selected, Room, Error);
        return [Room = MoveTemp(Room), Error = Text(Error)](URpgLobby& Self) {
            if (!Error.IsEmpty()) { Self.State.Error = Error; return; }
            UE_LOG(LogRpgPlay, Display, TEXT("LOBBY created %s code=%s"), *Text(Room.id), *Text(Room.join_ref));
            Self.EnterRoom(Text(Room.id), Text(Room.join_ref), Text(Room.host));
        };
    });
}
void URpgLobby::JoinByCode(FString Code)
{
    if (State.Screen != ERpgLobbyScreen::Entry || Code.TrimStartAndEnd().IsEmpty()) return;
    Run([Handle = Wire, Code = Bytes(Code.TrimStartAndEnd()), Selected = Bytes(State.SelectedCharacter)]() -> FApply {
        rpgwire::LobbyRoom Room;
        std::string Error;
        Handle->Client.JoinLobby(Code, Selected, Room, Error);
        return [Room = MoveTemp(Room), Error = Text(Error)](URpgLobby& Self) {
            if (!Error.IsEmpty()) { Self.State.Error = Error; return; }
            Self.EnterRoom(Text(Room.id), Text(Room.join_ref), Text(Room.host));
        };
    });
}

void URpgLobby::EnterRoom(FString Id, FString Code, FString Host)
{
    State.Screen = ERpgLobbyScreen::Party;
    State.LobbyId = MoveTemp(Id);
    State.Code = MoveTemp(Code);
    State.Host = MoveTemp(Host);
    State.bStreaming = false;
    State.Members.Reset();
    State.Dungeons.Reset();
    State.ChosenDungeon.Reset();
    UE_LOG(LogRpgPlay, Display, TEXT("LOBBY screen party"));
    WatchRoom();
    Run([Handle = Wire, Id = State.LobbyId]() -> FApply {
        std::vector<rpgwire::Dungeon> Dungeons;
        std::string Error;
        Handle->Client.ListDungeons(Dungeons, Error);
        return [Id, Dungeons = MoveTemp(Dungeons), Error = Text(Error)](URpgLobby& Self) {
            if (Self.State.LobbyId != Id) return;
            for (const auto& Item : Dungeons) Self.State.Dungeons.Add({Text(Item.key), Text(Item.name)});
            Self.State.Error = Error;
        };
    });
}

void URpgLobby::WatchRoom()
{
    if (Wire->Stream) Wire->Stream->TryCancel();
    const auto Handle = Wire;
    const auto Context = MakeShared<grpc::ClientContext, ESPMode::ThreadSafe>();
    Handle->Stream = Context;
    const TWeakObjectPtr<URpgLobby> Weak(this);
    rpgwire::LobbyRoom Room;
    Room.id = Bytes(State.LobbyId);
    Room.join_ref = Bytes(State.Code);
    Async(EAsyncExecution::Thread, [Handle, Context, Weak, Room = MoveTemp(Room)] {
        std::string Error;
        const bool Ok = Handle->Client.StreamLobby(Room, *Context, [Weak, Context](const auto& Update, const auto& Encounter) {
            AsyncTask(ENamedThreads::GameThread, [Weak, Context, Update, Encounter] {
                auto* Self = Weak.Get();
                if (!Self || Self->bClosed || Self->Wire->Stream != Context) return;
                if (!Encounter.empty()) { Self->HandOff(Text(Encounter)); return; }
                auto& Model = Self->State;
                Model.bStreaming = true;
                Model.Host = Text(Update.host);
                Model.Members.Reset();
                int32 Ready = 0;
                for (const auto& Item : Update.members)
                {
                    Model.Members.Add({Text(Item.player), Text(Item.character), Text(Item.name), Item.host, Item.ready, Item.connected});
                    if (Item.player == Bytes(Model.Player)) Model.SelectedCharacter = Text(Item.character);
                    Ready += Item.ready ? 1 : 0;
                }
                UE_LOG(LogRpgPlay, Display, TEXT("LOBBY members n=%d ready=%d"), Model.Members.Num(), Ready);
                Self->Publish();
            });
        }, Error);
        AsyncTask(ENamedThreads::GameThread, [Weak, Context, Ok, Error = Text(Error)] {
            auto* Self = Weak.Get();
            if (!Self || Self->bClosed || Self->Wire->Stream != Context) return;
            Self->State.bStreaming = false;
            Self->State.Error = Ok ? TEXT("Lobby stream ended before an encounter arrived.") : Error;
            Self->Publish();
        });
    });
}

void URpgLobby::SetReady(bool bReady)
{
    if (State.Screen != ERpgLobbyScreen::Party || !State.bStreaming) return;
    Run([Handle = Wire, Id = Bytes(State.LobbyId), bReady]() -> FApply {
        std::string Error;
        Handle->Client.SetReady(Id, bReady, Error);
        return [Error = Text(Error)](URpgLobby& Self) { Self.State.Error = Error; };
    });
}
void URpgLobby::ChooseDungeon(FString Key)
{
    if (State.Screen != ERpgLobbyScreen::Party || State.Player != State.Host ||
        !State.Dungeons.ContainsByPredicate([&Key](const auto& Item) { return Item.Key == Key; })) return;
    State.ChosenDungeon = MoveTemp(Key);
    UE_LOG(LogRpgPlay, Display, TEXT("LOBBY dungeon %s"), *State.ChosenDungeon);
    Publish();
}
void URpgLobby::Start()
{
    if (State.Screen != ERpgLobbyScreen::Party || !State.StartRefusal().IsEmpty()) return;
    Run([Handle = Wire, Id = Bytes(State.LobbyId), Key = Bytes(State.ChosenDungeon)]() -> FApply {
        std::string Encounter, Error;
        Handle->Client.StartEncounter(Id, Key, Encounter, Error);
        return [Encounter = Text(Encounter), Error = Text(Error)](URpgLobby& Self) {
            if (Encounter.IsEmpty()) { Self.State.Error = Error; return; }
            Self.HandOff(Encounter);
        };
    });
}
void URpgLobby::Leave()
{
    if (State.bBusy) return;
    if (State.Screen != ERpgLobbyScreen::Party)
    {
        State.Screen = ERpgLobbyScreen::Characters;
        State.Draft = {};
        State.Error.Reset();
        Publish();
        return;
    }
    Run([Handle = Wire, Id = Bytes(State.LobbyId)]() -> FApply {
        std::string Error;
        Handle->Client.LeaveLobby(Id, Error);
        return [Error = Text(Error)](URpgLobby& Self) {
            if (!Error.IsEmpty()) { Self.State.Error = Error; return; }
            if (auto Context = MoveTemp(Self.Wire->Stream)) Context->TryCancel();
            Self.State.LobbyId.Reset();
            Self.State.Screen = ERpgLobbyScreen::Entry;
            UE_LOG(LogRpgPlay, Display, TEXT("LOBBY screen entry"));
        };
    });
}
void URpgLobby::HandOff(const FString& Encounter)
{
    if (bClosed || Encounter.IsEmpty() || State.SelectedCharacter.IsEmpty()) return;
    FRpgTarget Target = Connection;
    Target.Session = Encounter;
    Target.Member = State.SelectedCharacter;
    UE_LOG(LogRpgPlay, Display, TEXT("LOBBY start encounter=%s"), *Target.Session);
    UE_LOG(LogRpgPlay, Display, TEXT("SEAT member=%s session=%s"), *Target.Member, *Target.Session);
    Close();
    if (OnSeat) OnSeat(Target);
}
void URpgLobby::CopyCode() const
{
    if (!State.Code.IsEmpty()) FPlatformApplicationMisc::ClipboardCopy(*State.Code);
}
void URpgLobby::Close()
{
    bClosed = true;
    if (Wire && Wire->Stream)
    {
        Wire->Stream->TryCancel();
        Wire->Stream.Reset();
    }
}
void URpgLobby::BeginDestroy() { Close(); Super::BeginDestroy(); }
