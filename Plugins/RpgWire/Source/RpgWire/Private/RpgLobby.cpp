#include "RpgLobby.h"
#include "RpgRead.h"
#include "RpgRestartFlow.h"
#include "RpgLog.h"

#include <algorithm>
#include <chrono>
#include <grpcpp/grpcpp.h>
#include "dnd5e/api/v1alpha1/character.grpc.pb.h"
#include "dnd5e/api/lobby/v1alpha1/service.grpc.pb.h"
#include "dnd5e/api/session/v1alpha1/service.grpc.pb.h"

namespace rpgwire
{
namespace cpb = dnd5e::api::v1alpha1;
namespace lpb = dnd5e::api::lobby::v1alpha1;
namespace spb = dnd5e::api::session::v1alpha1;
namespace
{
bool Accepted(const grpc::Status& status, std::string& error)
{
    error = status.error_message();
    return status.ok();
}
template<typename Service, typename Request, typename Response, typename Method>
bool Unary(std::shared_ptr<grpc::Channel> channel, std::unique_ptr<grpc::ClientContext> ctx,
           Method method, const Request& request, Response& response, std::string& error)
{
    auto stub = Service::NewStub(channel);
    return Accepted((stub.get()->*method)(ctx.get(), request, &response), error);
}
CharacterOptions::Choice ReadChoice(const cpb::Choice& wire)
{
    CharacterOptions::Choice out{wire.id(), wire.description(), cpb::ChoiceCategory_Name(wire.choice_type()), wire.choose_count(), {}};
    auto add = [&out](std::string name) {
        if (!name.empty() && !name.ends_with("_UNSPECIFIED")) out.options.push_back({name, name});
    };
    for (const auto value : wire.skill_options().available()) add(cpb::Skill_Name(static_cast<cpb::Skill>(value)));
    for (const auto value : wire.language_options().available()) add(cpb::Language_Name(static_cast<cpb::Language>(value)));
    for (const auto value : wire.tool_options().available()) add(cpb::Tool_Name(static_cast<cpb::Tool>(value)));
    for (const auto value : wire.fighting_style_options().available()) add(cpb::FightingStyle_Name(static_cast<cpb::FightingStyle>(value)));
    for (const auto& ref : wire.spell_options().available_refs()) add(ref);
    for (const auto& bundle : wire.equipment_options().bundles())
    {
        if (bundle.category_choices().empty()) out.options.push_back({bundle.id(), bundle.label()});
        else if (bundle.category_choices_size() == 1 && bundle.category_choices(0).choose() == 1)
        {
            // A bundle with one open weapon pick can be shown as explicit
            // bundle/weapon rows, using only the engine's concrete options.
            for (const auto& item : bundle.category_choices(0).options())
            {
                if (!item.has_weapon()) continue;
                const auto ref = cpb::Weapon_Name(item.weapon());
                const auto& label = item.equipment_detail().name();
                out.options.push_back({bundle.id() + "|" + ref, bundle.label() + " — " + (label.empty() ? ref : label)});
            }
        }
    }
    return out;
}

template<typename Entries>
CharacterOptions::Item CatalogItem(std::string reference, std::string name, const Entries& entries)
{
    CharacterOptions::Item out{std::move(reference), std::move(name), {}};
    for (const auto& item : entries) out.choices.push_back(ReadChoice(item));
    return out;
}

bool WriteChoices(const std::vector<DraftChoice>& choices, cpb::ChoiceSource source,
                  google::protobuf::RepeatedPtrField<cpb::ChoiceData>* out, std::string& error)
{
    for (const auto& choice : choices)
    {
        auto& wire = *out->Add();
        cpb::ChoiceCategory kind;
        if (!cpb::ChoiceCategory_Parse(choice.kind, &kind)) { error = "Unknown choice category: " + choice.kind; return false; }
        wire.set_category(kind);
        wire.set_source(source);
        wire.set_choice_id(choice.id);
        for (const auto& selection : choice.selections)
        {
            cpb::Skill skill;
            cpb::Language language;
            cpb::Tool tool;
            cpb::FightingStyle style;
            if (kind == cpb::CHOICE_CATEGORY_SKILLS && cpb::Skill_Parse(selection, &skill)) wire.mutable_skills()->add_skills(skill);
            else if (kind == cpb::CHOICE_CATEGORY_LANGUAGES && cpb::Language_Parse(selection, &language)) wire.mutable_languages()->add_languages(language);
            else if (kind == cpb::CHOICE_CATEGORY_TOOLS && cpb::Tool_Parse(selection, &tool)) wire.mutable_tools()->add_tools(tool);
            else if (kind == cpb::CHOICE_CATEGORY_FIGHTING_STYLE && cpb::FightingStyle_Parse(selection, &style)) wire.mutable_fighting_style()->set_style(style);
            else if (kind == cpb::CHOICE_CATEGORY_SPELLS || kind == cpb::CHOICE_CATEGORY_CANTRIPS) wire.mutable_spells()->add_spell_refs(selection);
            else if (kind == cpb::CHOICE_CATEGORY_EQUIPMENT)
            {
                const auto split = selection.find('|');
                wire.set_option_id(selection.substr(0, split));
                auto* equipment = wire.mutable_equipment();
                if (split != std::string::npos)
                {
                    cpb::Weapon weapon;
                    if (!cpb::Weapon_Parse(selection.substr(split + 1), &weapon))
                    {
                        error = "Unknown weapon selection: " + selection;
                        return false;
                    }
                    equipment->add_items()->set_weapon(weapon);
                }
            }
            else { error = "Unsupported selection for " + choice.id + ": " + selection; return false; }
        }
    }
    return true;
}

}
LobbySubscription::LobbySubscription() : context_(std::make_unique<grpc::ClientContext>()) {}
LobbySubscription::~LobbySubscription() = default;
void LobbySubscription::Cancel() { context_->TryCancel(); }

Lobby::Lobby(Options options)
    : options_(std::move(options)), channel_(grpc::CreateChannel(options_.address, grpc::InsecureChannelCredentials())) {}

std::unique_ptr<grpc::ClientContext> Lobby::Context() const
{
    auto ctx = std::make_unique<grpc::ClientContext>();
    ctx->AddMetadata("authorization", "Dev " + options_.player_id);
    ctx->set_deadline(std::chrono::system_clock::now() + std::chrono::seconds(10));
    return ctx;
}

#define RPG_CALL(Package, Service, Method) \
    Unary<Package::Service>(channel_, Context(), &Package::Service::Stub::Method, req, res, error)
#define CHARACTER_CALL(Method) RPG_CALL(cpb, CharacterService, Method)
#define LOBBY_CALL(Method) RPG_CALL(lpb, LobbyService, Method)

bool Lobby::ListCharacters(std::vector<Character>& out, std::string& error)
{
    cpb::ListCharactersRequest req;
    cpb::ListCharactersResponse res;
    std::vector<Character> listed;
    do
    {
        if (!CHARACTER_CALL(ListCharacters)) return false;
        for (const auto& item : res.characters()) listed.push_back(ReadCharacter(item));
        req.set_page_token(res.next_page_token());
    } while (!req.page_token().empty());
    out = std::move(listed);
    return true;
}
bool Lobby::ListCharacterOptions(CharacterOptions& out, std::string& error)
{
    CharacterOptions listed;
    {
        cpb::ListRacesRequest req;
        cpb::ListRacesResponse res;
        do
        {
            if (!CHARACTER_CALL(ListRaces)) return false;
            for (const auto& item : res.races())
            {
                auto range = CatalogItem(cpb::Race_Name(item.race_id()), item.name(), item.choices());
                // Do not offer already-granted languages as a bonus choice.
                for (const auto given : item.languages())
                {
                    const auto ref = cpb::Language_Name(static_cast<cpb::Language>(given));
                    for (auto& choice : range.choices)
                        if (choice.kind == "CHOICE_CATEGORY_LANGUAGES")
                            std::erase_if(choice.options, [&ref](const auto& option) { return option.ref == ref; });
                }
                listed.races.push_back(std::move(range));
            }
            req.set_page_token(res.next_page_token());
        } while (!req.page_token().empty());
    }
    {
        cpb::ListClassesRequest req;
        cpb::ListClassesResponse res;
        do
        {
            if (!CHARACTER_CALL(ListClasses)) return false;
            for (const auto& item : res.classes()) listed.classes.push_back(CatalogItem(cpb::Class_Name(item.class_id()), item.name(), item.choices()));
            req.set_page_token(res.next_page_token());
        } while (!req.page_token().empty());
    }
    {
        cpb::ListBackgroundsRequest req;
        cpb::ListBackgroundsResponse res;
        do
        {
            if (!CHARACTER_CALL(ListBackgrounds)) return false;
            for (const auto& item : res.backgrounds()) listed.backgrounds.push_back(CatalogItem(cpb::Background_Name(item.background_id()), item.name(), item.choices()));
            req.set_page_token(res.next_page_token());
        } while (!req.page_token().empty());
    }
    out = std::move(listed);
    return true;
}
bool Lobby::CreateDraft(std::string& id, std::string& error)
{
    cpb::CreateDraftRequest req;
    cpb::CreateDraftResponse res;
    req.set_player_id(options_.player_id);
    if (!CHARACTER_CALL(CreateDraft)) return false;
    id = res.draft().id();
    return true;
}
bool Lobby::UpdateDraftName(const std::string& id, const std::string& name, std::string& error)
{
    cpb::UpdateNameRequest req;
    cpb::UpdateNameResponse res;
    req.set_draft_id(id);
    req.set_name(name);
    return CHARACTER_CALL(UpdateName);
}
#define RPG_UPDATE_DRAFT(Field, Setter, Choices, Source) \
    bool Lobby::UpdateDraft##Field(const std::string& id, const std::string& ref, const std::vector<DraftChoice>& choices, std::string& error) \
    { \
        cpb::Field value; \
        if (!cpb::Field##_Parse(ref, &value)) { error = "Unknown " #Field " reference: " + ref; return false; } \
        cpb::Update##Field##Request req; \
        cpb::Update##Field##Response res; \
        req.set_draft_id(id); \
        req.Setter(value); \
        if (!WriteChoices(choices, cpb::Source, req.Choices(), error)) return false; \
        return CHARACTER_CALL(Update##Field); \
    }
RPG_UPDATE_DRAFT(Race, set_race, mutable_race_choices, CHOICE_SOURCE_RACE)
RPG_UPDATE_DRAFT(Class, set_class_, mutable_class_choices, CHOICE_SOURCE_CLASS)
RPG_UPDATE_DRAFT(Background, set_background, mutable_background_choices, CHOICE_SOURCE_BACKGROUND)
#undef RPG_UPDATE_DRAFT

bool Lobby::UpdateAbilityScores(const std::string& id, const std::array<int, 6>& scores, std::string& error)
{
    cpb::UpdateAbilityScoresRequest req;
    cpb::UpdateAbilityScoresResponse res;
    req.set_draft_id(id);
    auto* value = req.mutable_ability_scores();
    value->set_strength(scores[0]); value->set_dexterity(scores[1]); value->set_constitution(scores[2]);
    value->set_intelligence(scores[3]); value->set_wisdom(scores[4]); value->set_charisma(scores[5]);
    return CHARACTER_CALL(UpdateAbilityScores);
}

bool Lobby::ValidateDraft(const std::string& id, DraftValidation& out, std::string& error)
{
    cpb::ValidateDraftRequest req;
    cpb::ValidateDraftResponse res;
    req.set_draft_id(id);
    if (!CHARACTER_CALL(ValidateDraft)) return false;
    out = {};
    out.complete = res.is_complete();
    out.valid = res.is_valid();
    for (const auto& issue : res.validation().issues())
    {
        if (issue.severity() == cpb::ValidationResult::SEVERITY_INCOMPLETE)
            out.missing.push_back(cpb::ValidationField_Name(issue.field()));
        if (!issue.message().empty()) out.words.push_back(issue.message());
    }
    return true;
}
bool Lobby::FinalizeDraft(const std::string& id, Character& out, std::string& error)
{
    cpb::FinalizeDraftRequest req;
    cpb::FinalizeDraftResponse res;
    req.set_draft_id(id);
    if (!CHARACTER_CALL(FinalizeDraft)) return false;
    out = ReadCharacter(res.character());
    return true;
}
bool Lobby::CreateLobby(const std::string& character, LobbyRoom& out, std::string& error)
{
    lpb::CreateLobbyRequest req;
    lpb::CreateLobbyResponse res;
    req.set_campaign_id("default-campaign"); // same development campaign as the web
    req.set_character_id(character);
    if (!LOBBY_CALL(CreateLobby)) return false;
    out = {};
    out.id = res.lobby_id();
    out.join_ref = res.join_ref();
    out.host = res.host_player_id();
    return true;
}
bool Lobby::JoinLobby(const std::string& code, const std::string& character, LobbyRoom& out, std::string& error)
{
    lpb::JoinLobbyRequest req;
    lpb::JoinLobbyResponse res;
    req.set_join_ref(code);
    req.set_character_id(character);
    if (!LOBBY_CALL(JoinLobby)) return false;
    out = {};
    out.id = res.lobby_id();
    out.join_ref = code;
    for (const auto& member : res.members())
    {
        if (member.is_host()) out.host = member.player_id();
        out.members.push_back(ReadLobbyMember(member));
    }
    return true;
}
bool Lobby::SetReady(const std::string& id, bool ready, std::string& error)
{
    lpb::SetReadyRequest req;
    lpb::SetReadyResponse res;
    req.set_lobby_id(id);
    req.set_ready(ready);
    return LOBBY_CALL(SetReady);
}
bool Lobby::LeaveLobby(const std::string& id, std::string& error)
{
    lpb::LeaveLobbyRequest req;
    lpb::LeaveLobbyResponse res;
    req.set_lobby_id(id);
    return LOBBY_CALL(LeaveLobby);
}
bool Lobby::StartEncounter(const std::string& id, const std::string& dungeon, std::string& encounter, std::string& error)
{
    lpb::StartEncounterRequest req;
    lpb::StartEncounterResponse res;
    req.set_lobby_id(id);
    req.set_dungeon_key(dungeon);
    if (!LOBBY_CALL(StartEncounter)) return false;
    encounter = res.encounter_id();
    return true;
}
bool Lobby::Active(std::string& lobby, std::string& encounter, std::string& error)
{
    lpb::GetMyActiveLobbyRequest req; lpb::GetMyActiveLobbyResponse res;
    if (!LOBBY_CALL(GetMyActiveLobby)) return false;
    lobby = res.lobby_id(); encounter = res.encounter_id(); return true;
}
bool Lobby::Solo(const std::string& lobby, const std::string& character, std::string& error)
{
    // GetMyActiveLobby identifies the room, not its host or its members. Read
    // the first authoritative roster; disconnected members still count.
    lpb::StreamLobbyRequest req; req.set_lobby_id(lobby);
    auto ctx = Context(); auto stub = lpb::LobbyService::NewStub(channel_);
    auto stream = stub->StreamLobby(ctx.get(),req); lpb::LobbyEvent event;
    if (!stream->Read(&event)) { error = "Could not verify the solo lobby: " + stream->Finish().error_message(); return false; }
    ctx->TryCancel(); (void)stream->Finish();
    if (event.has_snapshot() && event.snapshot().members_size() == 1)
    {
        const auto& m = event.snapshot().members(0);
        if (m.is_host() && m.player_id() == options_.player_id && m.character_id() == character) return true;
    }
    error = "Only the solo host can end this run"; return false;
}
bool Lobby::Abandon(const std::string& lobby, std::string& error)
{
    lpb::AbandonEncounterRequest req; lpb::AbandonEncounterResponse res;
    req.set_lobby_id(lobby); return LOBBY_CALL(AbandonEncounter);
}
bool Lobby::AbandonSolo(const std::string& room,const std::string& run,const std::string& character,std::string& error)
{
    return EndSoloRun(*this,room,run,character,error);
}
bool Lobby::Restart(RestartTicket& ticket, std::string& next, std::string& error)
{
    return AdvanceRestart(*this,ticket,next,error);
}
bool Lobby::ListDungeons(std::vector<Dungeon>& out, std::string& error)
{
    lpb::ListDungeonsRequest req;
    lpb::ListDungeonsResponse res;
    if (!LOBBY_CALL(ListDungeons)) return false;
    out.clear();
    for (const auto& dungeon : res.dungeons()) out.push_back(ReadDungeon(dungeon));
    return true;
}
bool Lobby::GetSeat(const std::string& character, std::string& session, std::string& error)
{
    spb::GetSeatRequest req;
    spb::GetSeatResponse res;
    req.set_character(character);
    auto stub = spb::SessionService::NewStub(channel_);
    const auto status = stub->GetSeat(Context().get(), req, &res);
    if (status.error_code() == grpc::StatusCode::NOT_FOUND)
    {
        session.clear();
        error.clear();
        return true;
    }
    if (!Accepted(status, error)) return false;
    session = res.session();
    return true;
}

bool Lobby::StreamLobby(LobbyRoom room, LobbySubscription& subscription,
                        const std::function<void(const LobbyRoom&, const std::string&)>& on_room, std::string& error)
{
    auto& context = *subscription.context_;
    context.AddMetadata("authorization", "Dev " + options_.player_id);
    lpb::StreamLobbyRequest req;
    req.set_lobby_id(room.id);
    auto stub = lpb::LobbyService::NewStub(channel_);
    auto reader = stub->StreamLobby(&context, req);
    lpb::LobbyEvent event;
    bool snapshot = false;
    auto find = [&room](const std::string& player) {
        return std::find_if(room.members.begin(), room.members.end(),
            [&player](const LobbyMember& member) { return member.player == player; });
    };
    while (reader->Read(&event))
    {
        if (!snapshot && !event.has_snapshot())
        {
            context.TryCancel();
            static_cast<void>(reader->Finish());
            error = "Lobby stream did not start with a snapshot";
            return false;
        }
        std::string encounter;
        switch (event.event_case())
        {
        case lpb::LobbyEvent::kSnapshot:
            snapshot = true;
            room.host.clear();
            room.members.clear();
            for (const auto& member : event.snapshot().members())
            {
                if (member.is_host()) room.host = member.player_id();
                room.members.push_back(ReadLobbyMember(member));
            }
            break;
        case lpb::LobbyEvent::kMemberJoined:
        {
            auto member = ReadLobbyMember(event.member_joined().member());
            auto it = find(member.player);
            if (it == room.members.end()) room.members.push_back(std::move(member));
            else *it = std::move(member);
            break;
        }
        case lpb::LobbyEvent::kMemberLeft:
        {
            auto it = find(event.member_left().player_id());
            if (it != room.members.end()) room.members.erase(it);
            break;
        }
        case lpb::LobbyEvent::kMemberReady:
        {
            auto it = find(event.member_ready().player_id());
            if (it != room.members.end()) it->ready = event.member_ready().ready();
            break;
        }
        case lpb::LobbyEvent::kMemberConnectionChanged:
        {
            auto it = find(event.member_connection_changed().player_id());
            if (it != room.members.end()) it->connected = event.member_connection_changed().connected();
            break;
        }
        case lpb::LobbyEvent::kHostChanged:
            room.host = event.host_changed().player_id();
            for (auto& member : room.members) member.host = member.player == room.host;
            break;
        case lpb::LobbyEvent::kEncounterStarted:
            room.status = LobbyRoom::Status::Started;
            encounter = event.encounter_started().encounter_id();
            break;
        default: continue;
        }
        on_room(room, encounter);
    }
    const auto status = reader->Finish();
    if (status.error_code() == grpc::StatusCode::RESOURCE_EXHAUSTED)
        UE_LOG(LogRpgWire, Warning, TEXT("Lobby stream lagged: %s"), UTF8_TO_TCHAR(status.error_message().c_str()));
    return Accepted(status, error);
}
#undef LOBBY_CALL
#undef CHARACTER_CALL
#undef RPG_CALL
} // namespace rpgwire
