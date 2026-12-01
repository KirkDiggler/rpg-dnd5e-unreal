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
    TArray<FRpgLobbyCatalogItem> OptionsOf(const std::vector<rpgwire::CharacterOptions::Item>& Options)
    {
        TArray<FRpgLobbyCatalogItem> Out;
        for (const auto& Option : Options)
        {
            FRpgLobbyCatalogItem Item{{Text(Option.ref), Text(Option.name)}, {}};
            for (const auto& Choice : Option.choices)
            {
                FRpgLobbyChoice Group{Text(Choice.id), Text(Choice.name), Text(Choice.kind), Choice.count, {}};
                for (const auto& Entry : Choice.options) Group.Options.Add({Text(Entry.ref), Text(Entry.name)});
                Item.Choices.Add(MoveTemp(Group));
            }
            Out.Add(MoveTemp(Item));
        }
        return Out;
    }
    std::vector<rpgwire::DraftChoice> ChoicesOf(const FRpgLobbyDraft& Draft, const FString& Field)
    {
        std::vector<rpgwire::DraftChoice> Out;
        for (const auto& Choice : Draft.VisibleChoices(Field))
        {
            const auto* Picks = Draft.Picks.Find(Choice.Id);
            if (!Picks || Picks->IsEmpty()) continue;
            rpgwire::DraftChoice Pick{Bytes(Choice.Id), Bytes(Choice.Kind), {}};
            for (const auto& Ref : *Picks) if (!Ref.IsEmpty()) Pick.selections.push_back(Bytes(Ref));
            if (!Pick.selections.empty()) Out.push_back(MoveTemp(Pick));
        }
        return Out;
    }

}

struct URpgLobby::FWire
{
    explicit FWire(const FRpgTarget& Target) : Client({Bytes(Target.Address), Bytes(Target.Player)}) {}
    rpgwire::Lobby Client;
    TSharedPtr<rpgwire::LobbySubscription, ESPMode::ThreadSafe> Stream;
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
    return Draft.bValidationKnown ? Draft.Missing : TArray<FString>{TEXT("name"), TEXT("race"), TEXT("class"), TEXT("background"), TEXT("ability scores")};
}

void FRpgLobbyDraft::ReadRefusal(const FString& Words)
{
    // The existing engine response is prose. Recognize only the five spans
    // it uses in its missing list, in the order it supplied them.
    constexpr auto Marker = TEXT("missing: [");
    const int32 Open = Words.Find(Marker);
    if (Open == INDEX_NONE) return;
    FString Remaining = Words.Mid(Open + FCString::Strlen(Marker));
    const int32 Close = Remaining.Find(TEXT("]"));
    if (Close == INDEX_NONE) return;
    Remaining.LeftInline(Close);
    TArray<FString> Fields;
    TSet<FString> Nested;
    while (!Remaining.IsEmpty())
    {
        Remaining.TrimStartInline();
        const TCHAR* Field = nullptr;
        for (const TCHAR* Candidate : {TEXT("name"), TEXT("race"), TEXT("class"), TEXT("background"), TEXT("ability scores")})
        {
            const int32 Length = FCString::Strlen(Candidate);
            if (Remaining.StartsWith(Candidate, ESearchCase::CaseSensitive) &&
                (Remaining.Len() == Length || FChar::IsWhitespace(Remaining[Length])))
            {
                Field = Candidate;
                Remaining.RightChopInline(Length);
                break;
            }
        }
        if (!Field) return;
        Fields.Add(Field);
        const FString Choices = FString::Printf(TEXT(" selection or %s choices"), Field);
        if (Remaining.RemoveFromStart(Choices, ESearchCase::CaseSensitive)) Nested.Add(Field);
        Remaining.TrimStartInline();
    }
    Missing = MoveTemp(Fields);
    ChoiceFields = MoveTemp(Nested);
    bValidationKnown = true;
}

TArray<FRpgLobbyChoice> FRpgLobbyDraft::VisibleChoices(const FString& Field) const
{
    if (!ChoiceFields.Contains(Field)) return {};
    const TArray<FRpgLobbyCatalogItem>* List = nullptr;
    const FString* Ref = nullptr;
    if (Field == TEXT("race")) { List = &Races; Ref = &Race; }
    if (Field == TEXT("class")) { List = &Classes; Ref = &Class; }
    if (Field == TEXT("background")) { List = &Backgrounds; Ref = &Background; }
    if (!List) return {};
    const auto* Item = List->FindByPredicate([Ref](const auto& Entry) { return Entry.Item.Ref == *Ref; });
    return Item ? Item->Choices : TArray<FRpgLobbyChoice>{};
}

void FRpgLobbyDraft::ResetChoices(const FString& Field)
{
    for (const auto& Choice : VisibleChoices(Field))
    {
        if (Picks.Contains(Choice.Id)) continue;
        auto& Selected = Picks.Add(Choice.Id);
        for (int32 I = 0; I < Choice.Count && I < Choice.Options.Num(); ++I) Selected.Add(Choice.Options[I].Ref);
    }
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
        std::string Id, Error, CatalogError, Refusal;
        rpgwire::CharacterOptions Options;
        rpgwire::Character Created;
        bool bFinalized = false;
        if (Handle->Client.CreateDraft(Id, Error))
        {
            bFinalized = Handle->Client.FinalizeDraft(Id, Created, Refusal);
            if (!bFinalized) Handle->Client.ListCharacterOptions(Options, CatalogError);
        }
        return [Id = Text(Id), Error = Text(Error), Words = Text(Refusal), bFinalized, Created = MoveTemp(Created), Options = MoveTemp(Options)](URpgLobby& Self) {
            if (Id.IsEmpty()) { Self.State.Error = Error; return; }
            if (bFinalized) { Self.RefreshCharacters(); return; }
            Self.State.Draft = {};
            Self.State.Draft.Id = Id;
            Self.State.Draft.Races = OptionsOf(Options.races);
            Self.State.Draft.Classes = OptionsOf(Options.classes);
            Self.State.Draft.Backgrounds = OptionsOf(Options.backgrounds);
            Self.State.Draft.ReadRefusal(Words);
            Self.State.Draft.bScoresShown = Self.State.DraftFields().Contains(TEXT("ability scores"));
            Self.State.Error = Words.IsEmpty() ? TEXT("The engine could not say why.") : Words;
            Self.State.Screen = ERpgLobbyScreen::Draft;
            UE_LOG(LogRpgPlay, Display, TEXT("LOBBY screen draft"));
            UE_LOG(LogRpgPlay, Display, TEXT("LOBBY draft missing=%s"), *FString::Join(Self.State.DraftFields(), TEXT(",")));
        };
    });
}

void URpgLobby::SetDraftField(FString FRpgLobbyDraft::* Field, FString Value)
{
    if (!State.bBusy && State.Screen == ERpgLobbyScreen::Draft) State.Draft.*Field = MoveTemp(Value);
}
void URpgLobby::SetDraftName(FString Value) { SetDraftField(&FRpgLobbyDraft::Name, MoveTemp(Value)); }
void URpgLobby::SetDraftRace(FString Value)
{
    SetDraftField(&FRpgLobbyDraft::Race, MoveTemp(Value));
    State.Draft.ResetChoices(TEXT("race"));
    Publish();
}
void URpgLobby::SetDraftClass(FString Value)
{
    SetDraftField(&FRpgLobbyDraft::Class, MoveTemp(Value));
    State.Draft.ResetChoices(TEXT("class"));
    Publish();
}
void URpgLobby::SetDraftBackground(FString Value)
{
    SetDraftField(&FRpgLobbyDraft::Background, MoveTemp(Value));
    State.Draft.ResetChoices(TEXT("background"));
    Publish();
}
void URpgLobby::SetDraftScore(int32 Index, int32 Value)
{
    if (State.Screen == ERpgLobbyScreen::Draft && !State.bBusy && State.Draft.Scores.IsValidIndex(Index))
        State.Draft.Scores[Index] = Value;
}
void URpgLobby::SetDraftChoice(FString Id, int32 Index, FString Ref)
{
    if (State.Screen != ERpgLobbyScreen::Draft || State.bBusy || Index < 0) return;
    for (const auto& Field : State.DraftFields())
    {
        for (const auto& Choice : State.Draft.VisibleChoices(Field))
        {
            if (Choice.Id != Id || Index >= Choice.Count || !Choice.Options.ContainsByPredicate(
                [&Ref](const auto& Option) { return Option.Ref == Ref; })) continue;
            auto& Picks = State.Draft.Picks.FindOrAdd(Id);
            if (Picks.Num() < Choice.Count) Picks.SetNum(Choice.Count);
            Picks[Index] = MoveTemp(Ref);
            return;
        }
    }
}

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
        const auto FieldShown = [&Draft](const TCHAR* Field) { return !Draft.bValidationKnown || Draft.Missing.Contains(Field); };
        std::array<int, 6> Scores{Draft.Scores[0], Draft.Scores[1], Draft.Scores[2], Draft.Scores[3], Draft.Scores[4], Draft.Scores[5]};
        const bool bUpdated =
            (!FieldShown(TEXT("name")) || Draft.Name.IsEmpty() || Client.UpdateDraftName(Id, Bytes(Draft.Name), Error)) &&
            (!FieldShown(TEXT("race")) || Draft.Race.IsEmpty() || Client.UpdateDraftRace(Id, Bytes(Draft.Race), ChoicesOf(Draft, TEXT("race")), Error)) &&
            (!FieldShown(TEXT("class")) || Draft.Class.IsEmpty() || Client.UpdateDraftClass(Id, Bytes(Draft.Class), ChoicesOf(Draft, TEXT("class")), Error)) &&
            (!FieldShown(TEXT("background")) || Draft.Background.IsEmpty() || Client.UpdateDraftBackground(Id, Bytes(Draft.Background), ChoicesOf(Draft, TEXT("background")), Error)) &&
            (!FieldShown(TEXT("ability scores")) || !Draft.bScoresShown || Client.UpdateAbilityScores(Id, Scores, Error));
        const bool bSaved = bUpdated && Client.FinalizeDraft(Id, Created, Error);
        return [bSaved, Created = MoveTemp(Created), Words = Text(Error)](URpgLobby& Self) {
            if (!bSaved)
            {
                Self.State.Error = Words.IsEmpty() ? TEXT("The engine could not say why.") : Words;
                Self.State.Draft.ReadRefusal(Words);
                Self.State.Draft.bScoresShown = Self.State.DraftFields().Contains(TEXT("ability scores"));
                for (const auto& Field : Self.State.DraftFields()) Self.State.Draft.ResetChoices(Field);
                UE_LOG(LogRpgPlay, Display, TEXT("LOBBY draft missing=%s"), *FString::Join(Self.State.DraftFields(), TEXT(",")));
                UE_LOG(LogRpgPlay, Display, TEXT("LOBBY draft refused %s"), *Self.State.Error);
                return;
            }
            Self.State.Draft = {};
            Self.State.Screen = ERpgLobbyScreen::Characters;
            Self.State.Characters.Add(CharacterOf(Created));
            Self.State.LastFinalizedCharacter = Text(Created.id);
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
    if (State.bBusy) return;
    State.ResumeSession.Reset(); State.SoloRoom.Reset(); State.bConfirmAbandon = false;
    Run([Handle = Wire, Id = MoveTemp(Id)]() -> FApply {
        std::string Session, Error, Room, RunId, Check;
        Handle->Client.GetSeat(Bytes(Id), Session, Error);
        const bool Solo = !Session.empty() && Handle->Client.Active(Room,RunId,Check) && RunId == Session && Handle->Client.Solo(Room,Bytes(Id),Check);
        return [Id, Session = Text(Session), SoloRoom = Solo ? Text(Room) : FString(), Error = Text(Error)](URpgLobby& Self) {
            if (!Error.IsEmpty()) { Self.State.Error = Error; return; }
            Self.State.SelectedCharacter = Id;
            Self.State.ResumeSession = Session;
            Self.State.SoloRoom = SoloRoom;
            if (Session.IsEmpty())
            {
                Self.State.Screen = ERpgLobbyScreen::Entry;
                UE_LOG(LogRpgPlay, Display, TEXT("LOBBY screen entry"));
            }
        };
    });
}
void URpgLobby::Resume() { if (!State.bBusy && !State.bConfirmAbandon) HandOff(State.ResumeSession); }
void URpgLobby::AskAbandon()
{
    if (State.Screen != ERpgLobbyScreen::Characters || State.bBusy || State.SoloRoom.IsEmpty() || State.ResumeSession.IsEmpty()) return;
    State.bConfirmAbandon = true; Publish();
}
void URpgLobby::CancelAbandon()
{
    if (State.bBusy) return;
    State.bConfirmAbandon = false; Publish();
}
void URpgLobby::ConfirmAbandon()
{
    if (State.Screen != ERpgLobbyScreen::Characters || !State.bConfirmAbandon || State.SoloRoom.IsEmpty() || State.bBusy) return;
    Run([Handle=Wire, Room=Bytes(State.SoloRoom), RunId=Bytes(State.ResumeSession), Id=Bytes(State.SelectedCharacter)]() -> FApply {
        std::string Error;
        const bool Ok = Handle->Client.AbandonSolo(Room,RunId,Id,Error);
        return [Ok, Why=Text(Error)](URpgLobby& Self) {
            Self.State.bConfirmAbandon = false; Self.State.SoloRoom.Reset(); Self.State.ResumeSession.Reset();
            if (!Ok) { Self.State.Error = Why.IsEmpty() ? TEXT("Could not verify abandonment; select your character again.") : Why; return; }
            Self.State.Screen = ERpgLobbyScreen::Entry;
            UE_LOG(LogRpgPlay, Display, TEXT("LOBBY abandoned solo; screen entry"));
        };
    });
}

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
    if (Wire->Stream) Wire->Stream->Cancel();
    const auto Handle = Wire;
    const auto Context = MakeShared<rpgwire::LobbySubscription, ESPMode::ThreadSafe>();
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
            if (auto Context = MoveTemp(Self.Wire->Stream)) Context->Cancel();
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
        Wire->Stream->Cancel();
        Wire->Stream.Reset();
    }
}
void URpgLobby::BeginDestroy() { Close(); Super::BeginDestroy(); }
