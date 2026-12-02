#pragma once

#include "RpgSession.h"
#include <array>

namespace rpgwire
{
struct LobbyMember
{
    std::string player, character, name;
    bool host = false, ready = false, connected = false;
};
struct LobbyRoom
{
    std::string id, join_ref, host;
    std::vector<LobbyMember> members;
    enum class Status { Waiting, Started } status = Status::Waiting;
};
struct Dungeon { std::string key, name; };
// A checkpoint for one confirmed restart. IDs are distinct: abandon takes a lobby,
// whereas GetSeat returns a run. The replacement lobby is never an abandon target.
struct RestartTicket
{
    std::string original, character, dungeon, original_lobby;
    bool abandon_sent = false, abandoned = false, create_sent = false;
    std::string replacement_lobby, recovery_candidate;
};
struct DraftValidation
{
    bool complete = false, valid = false;
    std::vector<std::string> missing, words;
};
struct DraftChoice
{
    std::string id, kind;
    std::vector<std::string> selections;
};
struct CharacterOptions
{
    struct Option { std::string ref, name; };
    struct Choice
    {
        std::string id, name, kind;
        int count = 0;
        std::vector<Option> options;
    };
    struct Item { std::string ref, name; std::vector<Choice> choices; };
    std::vector<Item> races, classes, backgrounds;
};

// Cancellation uses the same gRPC runtime as the stream. Do not construct
// or cancel gRPC contexts across the Unreal shared-module boundary.
class RPGWIRE_API LobbySubscription
{
public:
    LobbySubscription();
    ~LobbySubscription();
    void Cancel();
private:
    friend class Lobby;
    std::unique_ptr<grpc::ClientContext> context_;
};

// Blocking, like Session. The callback for StreamLobby runs on the reader's
// thread and receives the current room after each authoritative snapshot/delta.
class RPGWIRE_API Lobby
{
public:
    using Options = Session::Options;
    explicit Lobby(Options options);
    bool ListCharacters(std::vector<Character>& out, std::string& error);
    bool ListCharacterOptions(CharacterOptions& out, std::string& error);
    bool CreateDraft(std::string& id, std::string& error);
    bool UpdateDraftName(const std::string& id, const std::string& name, std::string& error);
    bool UpdateDraftRace(const std::string& id, const std::string& ref, const std::vector<DraftChoice>& choices, std::string& error);
    bool UpdateDraftClass(const std::string& id, const std::string& ref, const std::vector<DraftChoice>& choices, std::string& error);
    bool UpdateDraftBackground(const std::string& id, const std::string& ref, const std::vector<DraftChoice>& choices, std::string& error);
    bool UpdateAbilityScores(const std::string& id, const std::array<int, 6>& scores, std::string& error);
    bool ValidateDraft(const std::string& id, DraftValidation& out, std::string& error);
    bool FinalizeDraft(const std::string& id, Character& out, std::string& error);
    bool CreateLobby(const std::string& character, LobbyRoom& out, std::string& error);
    bool JoinLobby(const std::string& code, const std::string& character, LobbyRoom& out, std::string& error);
    bool SetReady(const std::string& id, bool ready, std::string& error);
    bool LeaveLobby(const std::string& id, std::string& error);
    bool StartEncounter(const std::string& id, const std::string& dungeon, std::string& encounter, std::string& error);
    bool ListDungeons(std::vector<Dungeon>& out, std::string& error);
    bool Active(std::string& lobby, std::string& encounter, std::string& error);
    bool Solo(const std::string& lobby, const std::string& character, std::string& error);
    bool Abandon(const std::string& lobby, std::string& error);
    bool AbandonSolo(const std::string& room,const std::string& run,const std::string& character,std::string& error);
    bool Restart(RestartTicket& ticket, std::string& next, std::string& error);
    bool StreamLobby(LobbyRoom room, LobbySubscription& subscription,
                     const std::function<void(const LobbyRoom&, const std::string&)>& on_room, std::string& error);
    // Success with an empty session is the normal not-seated case.
    bool GetSeat(const std::string& character, std::string& session, std::string& error);
private:
    std::unique_ptr<grpc::ClientContext> Context() const;
    Options options_;
    std::shared_ptr<grpc::Channel> channel_;
};
} // namespace rpgwire
