#include "RpgSession.h"
#include "RpgRead.h"
#include "RpgLog.h"

#include <chrono>
#include <iterator>
#include <mutex>
#include <thread>
#include <grpcpp/grpcpp.h>

#include "dnd5e/api/lobby/v1alpha1/service.grpc.pb.h"
#include "dnd5e/api/session/v1alpha1/service.grpc.pb.h"
#include "dnd5e/api/session/v1alpha2/record_service.grpc.pb.h"
#include "dnd5e/api/session/v1alpha2/story_service.grpc.pb.h"
#include "dnd5e/api/v1alpha1/character.grpc.pb.h"

namespace rpgwire
{

namespace v1 = dnd5e::api::session::v1alpha1;
namespace v2 = dnd5e::api::session::v1alpha2;

namespace
{
    // The engine's words, with the call's name in front.
    bool Refused(const grpc::Status& status, const char* call, std::string* error)
    {
        if (error)
        {
            *error = std::string(call) + ": " + status.error_message();
        }
        return false;
    }

    Atlas::Cell CellOf(const v1::Position& position)
    {
        return Atlas::Cell(static_cast<int>(position.x()), static_cast<int>(position.y()));
    }
} // namespace

Session::Session(Options options)
    : options_(std::move(options))
    , channel_(grpc::CreateChannel(options_.address, grpc::InsecureChannelCredentials()))
{
}

std::unique_ptr<grpc::ClientContext> Session::Context() const
{
    std::unique_ptr<grpc::ClientContext> context(new grpc::ClientContext());
    context->AddMetadata("authorization", "Dev " + options_.player_id);
    context->set_deadline(std::chrono::system_clock::now() + std::chrono::seconds(10));
    return context;
}

bool Session::Atlas(const std::string& session, const std::string& member, struct Atlas* out, std::string* error)
{
    v1::GetAtlasResponse wire;
    if (!AtlasWire(session, member, &wire, error))
    {
        return false;
    }
    ReadAtlas(wire, *out);
    return true;
}

bool Session::AtlasWire(const std::string& session, const std::string& member,
                        v1::GetAtlasResponse* out, std::string* error)
{
    std::unique_ptr<v1::SessionService::Stub> stub = v1::SessionService::NewStub(channel_);
    v1::GetAtlasRequest request;
    request.set_session(session);
    request.set_member(member);
    std::unique_ptr<grpc::ClientContext> context = Context();
    const grpc::Status status = stub->GetAtlas(context.get(), request, out);
    if (!status.ok())
    {
        if (error)
        {
            *error = status.error_message();
        }
        return false;
    }
    return true;
}

bool Session::Characters(std::vector<Character>* out, std::string* error)
{
    namespace character = dnd5e::api::v1alpha1;
    std::unique_ptr<character::CharacterService::Stub> stub = character::CharacterService::NewStub(channel_);
    character::ListCharactersRequest request;
    character::ListCharactersResponse response;
    std::unique_ptr<grpc::ClientContext> context = Context();
    const grpc::Status status = stub->ListCharacters(context.get(), request, &response);
    if (!status.ok())
    {
        if (error)
        {
            *error = status.error_message();
        }
        return false;
    }
    out->clear();
    for (const auto& wire : response.characters())
    {
        out->push_back(ReadCharacter(wire));
    }
    return true;
}

bool Session::StartGame(const std::string& character_id, std::string* session, std::string* error)
{
    namespace lobby = dnd5e::api::lobby::v1alpha1;
    std::unique_ptr<lobby::LobbyService::Stub> stub = lobby::LobbyService::NewStub(channel_);

    lobby::CreateLobbyRequest create;
    create.set_campaign_id("default-campaign"); // the web's dev campaign (LobbyFlow.tsx)
    create.set_character_id(character_id);
    lobby::CreateLobbyResponse created;
    {
        std::unique_ptr<grpc::ClientContext> context = Context();
        const grpc::Status status = stub->CreateLobby(context.get(), create, &created);
        if (!status.ok())
        {
            if (error)
            {
                *error = "CreateLobby: " + status.error_message();
            }
            return false;
        }
    }

    lobby::SetReadyRequest ready;
    ready.set_lobby_id(created.lobby_id());
    ready.set_ready(true);
    lobby::SetReadyResponse readied;
    {
        std::unique_ptr<grpc::ClientContext> context = Context();
        const grpc::Status status = stub->SetReady(context.get(), ready, &readied);
        if (!status.ok())
        {
            if (error)
            {
                *error = "SetReady: " + status.error_message();
            }
            return false;
        }
    }

    lobby::StartEncounterRequest start;
    start.set_lobby_id(created.lobby_id());
    start.set_dungeon_key(""); // the default dungeon, as the web's lobby sends it
    lobby::StartEncounterResponse started;
    grpc::Status status;
    {
        std::unique_ptr<grpc::ClientContext> context = Context();
        status = stub->StartEncounter(context.get(), start, &started);
    }
    std::string recovery;
    if (!status.ok() && status.error_message().find("seated in session \"") != std::string::npos)
    {
        // A character sits in one run at a time, and the refusal names that run:
        //   ... is seated in session "<id>" ...
        // Leave it, as the character (the Exit verb: "the client just says
        // leave"), then start this lobby. One attempt.
        const std::string message = status.error_message();
        const size_t first = message.find("seated in session \"") + 19;
        const size_t last = message.find('\"', first);
        if (last != std::string::npos && last > first)
        {
            const std::string earlier = message.substr(first, last - first);
            v1::ExitRequest exit;
            exit.set_session(earlier);
            exit.set_member(character_id);
            v1::ExitResponse left;
            std::unique_ptr<grpc::ClientContext> exitContext = Context();
            std::unique_ptr<v1::SessionService::Stub> sessions = v1::SessionService::NewStub(channel_);
            const grpc::Status exited = sessions->Exit(exitContext.get(), exit, &left);
            recovery = " (left the earlier run " + earlier + (exited.ok() ? ")" : ": " + exited.error_message() + ")");
            if (exited.ok())
            {
                lobby::StartEncounterResponse retried;
                std::unique_ptr<grpc::ClientContext> retryContext = Context();
                status = stub->StartEncounter(retryContext.get(), start, &retried);
                started = retried;
            }
        }
    }
    if (!status.ok())
    {
        if (error)
        {
            *error = "StartEncounter: " + status.error_message() + recovery;
        }
        return false;
    }
    if (session)
    {
        *session = started.encounter_id();
    }
    return true;
}

bool Session::Afford(const std::string& session, const std::string& member, Afforded* out, std::string* error)
{
    std::unique_ptr<v1::SessionService::Stub> stub = v1::SessionService::NewStub(channel_);
    v1::AffordRequest request;
    request.set_session(session);
    request.set_member(member);
    v1::AffordResponse response;
    std::unique_ptr<grpc::ClientContext> context = Context();
    const grpc::Status status = stub->Afford(context.get(), request, &response);
    if (!status.ok())
    {
        return Refused(status, "Afford", error);
    }
    out->clock = static_cast<int>(response.clock());
    out->declarations.clear();
    for (const v1::Declaration& declaration : response.declarations())
    {
        out->declarations.push_back(ReadDeclaration(declaration));
    }
    return true;
}

bool Session::Move(const std::string& session, const std::string& member, const std::vector<Cell>& path,
                   const std::string& declaration_id, Walk* out, std::string* error)
{
    std::unique_ptr<v1::SessionService::Stub> stub = v1::SessionService::NewStub(channel_);
    v1::MoveRequest request;
    request.set_session(session);
    request.set_member(member);
    for (const Cell& cell : path)
    {
        v1::Position* position = request.add_path();
        position->set_x(cell.first);
        position->set_y(cell.second);
    }
    request.set_declaration_id(declaration_id);
    v1::MoveResponse response;
    std::unique_ptr<grpc::ClientContext> context = Context();
    const grpc::Status status = stub->Move(context.get(), request, &response);
    if (!status.ok())
    {
        return Refused(status, "Move", error);
    }
    out->steps.clear();
    for (const v1::Step& step : response.steps())
    {
        if (step.has_position())
        {
            out->steps.push_back(CellOf(step.position()));
        }
    }
    out->joined_combat = response.joined_combat();
    out->continues = response.continues();
    out->stop_reason = response.stop_reason();
    return true;
}

bool Session::Attack(const std::string& session, const std::string& attacker, const std::string& target,
                     const std::string& declaration_id, Swing* out, std::string* error)
{
    std::unique_ptr<v1::SessionService::Stub> stub = v1::SessionService::NewStub(channel_);
    v1::AttackRequest request;
    request.set_session(session);
    request.set_attacker(attacker);
    request.set_target(target);
    request.set_declaration_id(declaration_id);
    v1::AttackResponse response;
    std::unique_ptr<grpc::ClientContext> context = Context();
    const grpc::Status status = stub->Attack(context.get(), request, &response);
    if (!status.ok())
    {
        return Refused(status, "Attack", error);
    }
    out->roll = response.roll();
    out->total = response.total();
    out->against = response.against();
    out->hit = response.hit();
    out->critical = response.critical();
    out->paused = response.paused(); out->warded = response.warded();
    out->damage = response.damage();
    return true;
}

bool Session::Speak(const std::string& session, const std::string& member, const SpeechLine& line, std::string* error)
{
    auto stub = v1::SessionService::NewStub(channel_);
    v1::SpeakRequest request;
    request.set_session(session); request.set_member(member); request.set_member_id(line.member);
    request.set_option_id(line.id); request.set_revision(line.revision);
    v1::SpeakResponse response;
    auto context = Context();
    const auto status = stub->Speak(context.get(), request, &response);
    return status.ok() || Refused(status, "Speak", error);
}

bool Session::Wait(const std::string& session, const std::string& member, std::string* error)
{
    auto stub = v1::SessionService::NewStub(channel_);
    v1::WaitRequest request;
    request.set_session(session);
    request.set_member(member);
    v1::WaitResponse response;
    auto context = Context();
    const auto status = stub->Wait(context.get(), request, &response);
    if (!status.ok() && error) *error = status.error_message();
    return status.ok();
}

bool Session::EndTurn(const std::string& session, const std::string& member, const std::string& declaration_id,
                      std::string* next, bool* round_wrapped, std::string* error)
{
    std::unique_ptr<v1::SessionService::Stub> stub = v1::SessionService::NewStub(channel_);
    v1::EndTurnRequest request;
    request.set_session(session);
    request.set_member(member);
    request.set_declaration_id(declaration_id);
    v1::EndTurnResponse response;
    std::unique_ptr<grpc::ClientContext> context = Context();
    const grpc::Status status = stub->EndTurn(context.get(), request, &response);
    if (!status.ok())
    {
        return Refused(status, "EndTurn", error);
    }
    *next = response.next();
    *round_wrapped = response.round_wrapped();
    return true;
}

bool Session::Exit(const std::string& session, const std::string& member, std::string* error)
{
    std::unique_ptr<v1::SessionService::Stub> stub = v1::SessionService::NewStub(channel_);
    v1::ExitRequest request;
    request.set_session(session);
    request.set_member(member);
    v1::ExitResponse response;
    std::unique_ptr<grpc::ClientContext> context = Context();
    const grpc::Status status = stub->Exit(context.get(), request, &response);
    if (!status.ok())
    {
        return Refused(status, "Exit", error);
    }
    return true;
}

bool Session::Record(const std::string& session, const std::string& member, const std::string& after_id, int limit,
                     std::vector<RecordBeat>* out, std::string* error)
{
    bool more = false, restarted = false;
    return RecordPage(session, member, after_id, limit, out, more, restarted, error);
}

bool Session::RecordPage(const std::string& session, const std::string& member, const std::string& after_id, int limit,
                         std::vector<RecordBeat>* out, bool& more, bool& restarted, std::string* error)
{
    std::unique_ptr<v2::RecordService::Stub> stub = v2::RecordService::NewStub(channel_);
    v2::GetRecordRequest request;
    request.set_session(session);
    request.set_member(member);
    request.set_after_id(after_id);
    request.set_limit(limit);
    v2::GetRecordResponse response;
    std::unique_ptr<grpc::ClientContext> context = Context();
    const grpc::Status status = stub->GetRecord(context.get(), request, &response);
    if (!status.ok())
    {
        return Refused(status, "GetRecord", error);
    }
    out->clear();
    for (const v2::RecordEvent& event : response.events())
    {
        RecordBeat beat;
        beat.item = RecordBeat::Item::kEvent;
        beat.id = event.id();
        beat.at = event.at();
        beat.act = event.act();
        beat.beat = event.beat();
        beat.fields_json = event.fields_json();
        out->push_back(std::move(beat));
    }
    more = response.more();
    restarted = response.restarted();
    return true;
}

bool Session::OpenSeat(const std::string& session, const std::string& member, SeatOpening* out, std::string* error)
{
    constexpr int attempts = 4;
    constexpr int page_budget = 128;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
    SeatOpening opening;
    int pages = 0;
    auto fail = [error](const char* reason) { if (error) *error = reason; return false; };
    auto within_budget = [&] { return ++pages <= page_budget && std::chrono::steady_clock::now() < deadline; };
    auto stub = v1::SessionService::NewStub(channel_);
    v1::GetKnowledgeRequest request;
    request.set_session(session);
    request.set_member(member);

    for (int attempt = 0; attempt < attempts; ++attempt)
    {
        bool more, restarted;
        std::vector<RecordBeat> record;
        do
        {
            if (!within_budget()) return fail("Opening seat: retained record did not finish; reopen the run");
            if (!RecordPage(session, member, opening.record_after, 500, &record, more, restarted, error)) return false;
            if (restarted) return fail("Opening seat: record restarted; reopen the run");
            for (const auto& beat : record)
            {
                if (beat.id <= opening.record_after) return fail("Opening seat: record cursor did not advance");
                opening.record_after = beat.id;
            }
            if (more && record.empty()) return fail("Opening seat: empty record page with more pending");
            opening.record.insert(opening.record.end(), std::make_move_iterator(record.begin()), std::make_move_iterator(record.end()));
        } while (more);

        do
        {
            if (!within_budget()) return fail("Opening seat: retained story did not finish; reopen the run");
            grpc::ClientContext context;
            restarted = false;
            if (!StoryPage(session, member, opening.story_after, {}, context, more,
                [&](const Act& act) { opening.story.push_back(act); }, [&] { restarted = true; }, error)) return false;
            if (restarted) return fail("Opening seat: story restarted; reopen the run");
        } while (more);

        // Neither journal may advance across the read. The last *visible*
        // story id is not a whole-record cut, and Where is not an id at all.
        v1::GetKnowledgeResponse knowledge;
        const auto context = Context();
        const auto status = stub->GetKnowledge(context.get(), request, &knowledge);
        if (!status.ok()) return Refused(status, "GetKnowledge", error);
        if (!knowledge.has_where() || !knowledge.where().has_position() || !knowledge.has_atlas() ||
            !knowledge.has_view() || !knowledge.has_roster()) return fail("GetKnowledge: incomplete seat snapshot");
        if (!Afford(session, member, &opening.offered, error)) return false;

        if (!RecordPage(session, member, opening.record_after, 1, &record, more, restarted, error)) return false;
        if (restarted) return fail("Opening seat: record restarted; reopen the run");
        if (more || !record.empty()) continue;
        auto probe = opening.story_after;
        grpc::ClientContext story_context;
        if (!StoryPage(session, member, probe, {}, story_context, more,
            [](const Act&) {}, [&] { restarted = true; }, error)) return false;
        if (restarted) return fail("Opening seat: story restarted; reopen the run");
        if (more || probe != opening.story_after) continue;

        opening.where = CellOf(knowledge.where().position());
        ReadAtlas(knowledge.atlas(), opening.atlas);
        for (const auto& wire : knowledge.roster().members()) ReadMember(wire, opening.roster.emplace_back());
        for (const auto& wire : knowledge.view().sightings())
            if (wire.channel() == "sight") ReadSighting(wire, opening.view.emplace_back());
        *out = std::move(opening);
        return true;
    }
    return fail("Opening seat: the run did not hold still for a current snapshot; reopen the run");
}

bool Session::StoryPage(const std::string& session, const std::string& member, std::string& after,
                        const std::vector<Member>& roster, grpc::ClientContext& context, bool& more,
                        const std::function<void(const Act&)>& on_act, const std::function<void()>& on_restarted, std::string* error)
{
    context.AddMetadata("authorization", "Dev " + options_.player_id);
    context.set_deadline(std::chrono::system_clock::now() + std::chrono::seconds(10));
    auto stub = v2::StoryService::NewStub(channel_);
    v2::GetStoryRequest request;
    request.set_session(session); request.set_member(member); request.set_after_id(after); request.set_limit(128);
    v2::GetStoryResponse page;
    const auto status = stub->GetStory(&context, request, &page);
    if (!status.ok()) return Refused(status, "GetStory", error);
    if (page.restarted()) { after.clear(); on_restarted(); }
    if ((page.acts().empty() && page.more()) || (!page.acts().empty() &&
        (page.acts().begin()->id() <= after || !page.acts().rbegin()->run_end())))
    {
        if (error) *error = "GetStory: page did not advance to a complete id run";
        return false;
    }
    for (const auto& wire : page.acts())
    {
        Act act; ReadAct(wire, act, roster); act.catch_up = true;
        on_act(act); after = act.id;
    }
    more = page.more();
    return true;
}

bool Session::StreamEvents(const std::string& session, const std::string& member, const std::string& after_id,
                           const std::vector<Member>& roster, grpc::ClientContext& context,
                           const std::function<void(const Act&)>& on_act,
                           const std::function<void(const std::string&)>& on_lagged,
                           const std::function<void()>& on_restarted, std::string* error)
{
    context.AddMetadata("authorization", "Dev " + options_.player_id);
    auto stub = v2::StoryService::NewStub(channel_);
    v2::StreamEventsRequest request;
    request.set_session(session);
    request.set_member(member);
    request.set_after_id(after_id);
    auto reader = stub->StreamEvents(&context, request);
    v2::StreamEventsResponse response;
    std::vector<Act> run;
    while (reader->Read(&response))
    {
        if (response.has_act())
        {
            ReadAct(response.act(), run.emplace_back(), roster);
            if (response.act().run_end())
            {
                for (const Act& act : run) on_act(act);
                run.clear();
            }
        }
        else if (response.has_lagged()) on_lagged(response.lagged().last_id());
        else if (response.has_restarted())
        {
            // A lost cut is not a live suffix. Do not deliver the replay.
            on_restarted(); context.TryCancel(); (void)reader->Finish(); return true;
        }
    }
    const auto status = reader->Finish();
    if (!status.ok()) return Refused(status, "StreamEvents", error);
    if (!run.empty())
    {
        if (error) *error = "StreamEvents: incomplete act run";
        return false;
    }
    return true;
}

struct StoryReader::State
{
    std::mutex stop_lock;
    std::mutex context_lock;
    grpc::ClientContext* current = nullptr;
    bool stopping = false;
    std::thread reader;
};

StoryReader::StoryReader(Session& session, std::string run, std::string member, std::string after_id,
                         std::function<void(const Act&)> on_act, std::function<void(const std::string&)> on_invalidated)
    : state_(std::make_unique<State>())
{
    state_->reader = std::thread([state = state_.get(), &session, run = std::move(run), member = std::move(member),
        after = std::move(after_id), on_act = std::move(on_act), on_invalidated = std::move(on_invalidated)]() mutable
    {
        for (;;)
        {
            grpc::ClientContext context;
            {
                const std::lock_guard<std::mutex> lock(state->context_lock);
                if (state->stopping) break;
                state->current = &context;
            }
            bool lagged = false, restarted = false;
            std::string error;
            const bool ok = session.StreamEvents(run, member, after, {}, context, on_act,
                [&](const std::string& last) { after = last; lagged = true; },
                [&] { restarted = true; }, &error);
            {
                const std::lock_guard<std::mutex> lock(state->context_lock);
                state->current = nullptr;
                if (state->stopping) break;
            }
            if (ok && lagged && !restarted) continue;
            on_invalidated(restarted ? "Story restarted" : ok ? "Story stream ended" : error);
            break;
        }
    });
}

StoryReader::~StoryReader() { Stop(); }

void StoryReader::Stop()
{
    const std::lock_guard<std::mutex> stop(state_->stop_lock);
    {
        const std::lock_guard<std::mutex> lock(state_->context_lock);
        state_->stopping = true;
        if (state_->current) state_->current->TryCancel();
    }
    if (state_->reader.joinable()) state_->reader.join();
}

bool Session::Roster(const std::string& session, const std::string& member, std::vector<Member>* out, std::string* error)
{
    v1::GetRosterRequest request;
    request.set_session(session);
    request.set_member(member);
    v1::GetRosterResponse response;
    std::unique_ptr<v1::SessionService::Stub> stub = v1::SessionService::NewStub(channel_);
    std::unique_ptr<grpc::ClientContext> context = Context();
    const grpc::Status status = stub->GetRoster(context.get(), request, &response);
    if (!status.ok())
    {
        if (error)
        {
            *error = status.error_message();
        }
        return false;
    }
    out->clear();
    for (const auto& wire : response.members())
    {
        Member value;
        ReadMember(wire, value);
        out->push_back(value);
    }
    return true;
}

bool Session::View(const std::string& session, const std::string& member, std::vector<Sighting>* out, std::string* error)
{
    v1::GetViewRequest request;
    request.set_session(session);
    request.set_member(member);
    v1::GetViewResponse response;
    std::unique_ptr<v1::SessionService::Stub> stub = v1::SessionService::NewStub(channel_);
    std::unique_ptr<grpc::ClientContext> context = Context();
    const grpc::Status status = stub->GetView(context.get(), request, &response);
    if (!status.ok())
    {
        if (error) *error = status.error_message();
        return false;
    }
    UE_LOG(LogRpgWire, Verbose, TEXT("VIEWRAW %s"), UTF8_TO_TCHAR(response.DebugString().c_str()));
    out->clear();
    for (const auto& wire : response.sightings())
    {
        if (wire.channel() != "sight") continue; // another channel cannot withdraw a sight placement
        Sighting value;
        ReadSighting(wire, value);
        out->push_back(value);
    }
    return true;
}

namespace
{
    int CellCoordinate(double Value)
    {
        return static_cast<int>(Value);
    }
}

void ReadAtlas(const v1::GetAtlasResponse& wire, Atlas& out)
{
    out = Atlas();
    out.dungeon_key = wire.dungeon_key();
    for (const auto& cell : wire.cells())
    {
        out.cells.emplace_back(CellCoordinate(cell.x()), CellCoordinate(cell.y()));
    }
    for (const auto& region : wire.regions())
    {
        Atlas::Region value;
        value.id = region.id();
        value.archetype = region.archetype();
        for (const auto& cell : region.cells())
        {
            value.cells.emplace_back(CellCoordinate(cell.x()), CellCoordinate(cell.y()));
        }
        out.regions.push_back(value);
    }
    for (const auto& wall : wire.structural_walls())
    {
        Atlas::Authored& value = out.authored[wall.id()];
        value.height = wall.height();
        value.elevation = wall.elevation();
        value.openings = wall.openings_size();
    }
    for (const auto& door : wire.structural_doors())
    {
        Atlas::Authored& value = out.authored[door.id()];
        value.height = door.height();
        value.elevation = door.elevation();
        value.door = true;
    }
    for (const auto& placed : wire.placed())
    {
        Atlas::Placed value;
        value.id = placed.id();
        value.width = placed.placement().width();
        value.depth = placed.placement().depth();
        value.origin_x = placed.placement().origin().x();
        value.origin_y = placed.placement().origin().y();
        value.facing = placed.placement().facing();
        out.placed.push_back(value);
    }
    if (wire.has_start())
    {
        out.start = Atlas::Cell(CellCoordinate(wire.start().at().x()), CellCoordinate(wire.start().at().y()));
    }
}

} // namespace rpgwire
