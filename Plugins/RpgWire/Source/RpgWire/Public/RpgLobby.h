#pragma once

#include "RpgSession.h"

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
struct DraftValidation
{
    bool complete = false, valid = false;
    std::vector<std::string> missing, words;
};
struct CharacterOptions
{
    struct Item { std::string ref, name; };
    std::vector<Item> races, classes, backgrounds;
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
    bool UpdateDraftRace(const std::string& id, const std::string& ref, std::string& error);
    bool UpdateDraftClass(const std::string& id, const std::string& ref, std::string& error);
    bool UpdateDraftBackground(const std::string& id, const std::string& ref, std::string& error);
    bool ValidateDraft(const std::string& id, DraftValidation& out, std::string& error);
    bool FinalizeDraft(const std::string& id, Character& out, std::string& error);
    bool CreateLobby(const std::string& character, LobbyRoom& out, std::string& error);
    bool JoinLobby(const std::string& code, const std::string& character, LobbyRoom& out, std::string& error);
    bool SetReady(const std::string& id, bool ready, std::string& error);
    bool LeaveLobby(const std::string& id, std::string& error);
    bool StartEncounter(const std::string& id, const std::string& dungeon, std::string& encounter, std::string& error);
    bool ListDungeons(std::vector<Dungeon>& out, std::string& error);
    bool StreamLobby(LobbyRoom room, grpc::ClientContext& context,
                     const std::function<void(const LobbyRoom&, const std::string&)>& on_room, std::string& error);
    // Success with an empty session is the normal not-seated case.
    bool GetSeat(const std::string& character, std::string& session, std::string& error);
private:
    std::unique_ptr<grpc::ClientContext> Context() const;
    Options options_;
    std::shared_ptr<grpc::Channel> channel_;
};
} // namespace rpgwire
