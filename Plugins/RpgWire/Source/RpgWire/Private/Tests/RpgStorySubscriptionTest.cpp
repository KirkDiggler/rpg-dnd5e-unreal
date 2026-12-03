#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "RpgSession.h"
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <grpcpp/grpcpp.h>
#include "dnd5e/api/session/v1alpha1/service.grpc.pb.h"
#include "dnd5e/api/session/v1alpha2/record_service.grpc.pb.h"
#include "dnd5e/api/session/v1alpha2/story_service.grpc.pb.h"

namespace
{
namespace v1 = dnd5e::api::session::v1alpha1;
namespace v2 = dnd5e::api::session::v1alpha2;
class FOpeningFixture final : public v1::SessionService::Service, public v2::RecordService::Service, public v2::StoryService::Service
{
public:
    std::atomic<int> Snapshots{0};
    std::atomic<bool> MissingWhere{false}, Churn{false};

    grpc::Status GetKnowledge(grpc::ServerContext* Context, const v1::GetKnowledgeRequest* Req, v1::GetKnowledgeResponse* Response) override
    {
        const auto Auth = Context->client_metadata().find("authorization");
        if (Req->session() != "run" || Req->member() != "me" || Auth == Context->client_metadata().end() || Auth->second != "Dev player")
            return grpc::Status(grpc::StatusCode::PERMISSION_DENIED, "fixture requires the exact authenticated seat");
        const int Read = ++Snapshots;
        Response->mutable_atlas()->add_cells()->set_x(-9);
        Response->mutable_roster()->add_members()->set_id("me");
        Response->mutable_view();
        if (!MissingWhere)
        {
            auto* At = Response->mutable_where()->mutable_position();
            At->set_x(Read == 1 ? -3 : -9);
            At->set_y(Read == 1 ? 4 : 10);
        }
        return grpc::Status::OK;
    }

    grpc::Status Afford(grpc::ServerContext*, const v1::AffordRequest*, v1::AffordResponse*) override
    { return grpc::Status::OK; }

    grpc::Status GetRecord(grpc::ServerContext*, const v2::GetRecordRequest* Req, v2::GetRecordResponse* Page) override
    {
        const auto& After = Req->after_id();
        if (After.empty()) { Page->add_events()->set_id("A"); Page->set_more(true); }
        else if (After == "A") Page->add_events()->set_id("D");
        // Simulate a write during the first GetKnowledge. It has no seat story
        // row, so equality of the two visible story tails would miss it.
        else if (After == "D" && Snapshots > 0)
        {
            auto* Event = Page->add_events(); Event->set_id("E"); Event->set_beat("moved");
            Event->set_fields_json(R"({"member":"me","position":{"x":-9,"y":10}})");
        }
        else if (Churn && After >= "E")
        {
            const auto Latest = "Z" + std::to_string(Snapshots.load());
            if (Latest > After) Page->add_events()->set_id(Latest);
        }
        return grpc::Status::OK;
    }

    grpc::Status GetStory(grpc::ServerContext*, const v2::GetStoryRequest* Req, v2::GetStoryResponse* Page) override
    {
        const auto Add = [Page](const char* Id, bool End) { auto* Act = Page->add_acts(); Act->set_id(Id); Act->set_run_end(End); };
        const auto& After = Req->after_id();
        if (After.empty()) { Add("A", false); Add("A", true); Page->set_more(true); }
        else if (After == "A") Add("B", true);
        return grpc::Status::OK;
    }

    grpc::Status StreamEvents(grpc::ServerContext*, const v2::StreamEventsRequest* Req, grpc::ServerWriter<v2::StreamEventsResponse>* Writer) override
    {
        v2::StreamEventsResponse Msg;
        const auto Send = [&](const char* Id, bool End) {
            auto* Act = Msg.mutable_act(); Act->set_id(Id); Act->set_run_end(End); Writer->Write(Msg);
        };
        const auto& After = Req->after_id();
        if (After == "B" || After == "F")
        {
            const char* Id = After == "B" ? "F" : "G";
            if (After == "B") Send(Id, false);
            Send(Id, true);
            Msg.mutable_lagged()->set_last_id(Id); Writer->Write(Msg);
        }
        else if (After == "G")
        {
            Msg.mutable_restarted(); Writer->Write(Msg);
            Send("stale", true);
        }
        else return grpc::Status(grpc::StatusCode::FAILED_PRECONDITION, "wrong stream cursor");
        return grpc::Status::OK;
    }

    grpc::Status StreamRecord(grpc::ServerContext*, const v2::StreamRecordRequest* Req, grpc::ServerWriter<v2::StreamRecordResponse>* Writer) override
    {
        if (Req->after_id() != "E") return grpc::Status(grpc::StatusCode::FAILED_PRECONDITION, "wrong record cursor");
        v2::StreamRecordResponse Msg;
        Msg.mutable_event()->set_id("F"); Writer->Write(Msg);
        return grpc::Status::OK;
    }
};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryCatchUpTest, "RpgWire.Read.OpenSeatUsesCompleteCutsAndResumesTheirLiveSuffix", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStoryCatchUpTest::RunTest(const FString&)
{
    FOpeningFixture Fixture; grpc::ServerBuilder Builder; int Port = 0;
    Builder.AddListeningPort("127.0.0.1:0", grpc::InsecureServerCredentials(), &Port);
    Builder.RegisterService(static_cast<v1::SessionService::Service*>(&Fixture));
    Builder.RegisterService(static_cast<v2::RecordService::Service*>(&Fixture));
    Builder.RegisterService(static_cast<v2::StoryService::Service*>(&Fixture));
    auto Server = Builder.BuildAndStart();
    if (!TestTrue(TEXT("fixture listens"), Server && Port > 0)) return false;
    const std::string Address = "127.0.0.1:" + std::to_string(Port);
    rpgwire::Session Session({Address, "player"});
    rpgwire::SeatOpening Opening;
    std::string Error;
    if (!Session.OpenSeat("run", "me", &Opening, &Error))
    {
        AddError(FString(UTF8_TO_TCHAR(Error.c_str())));
        return false;
    }
    TestTrue(TEXT("record-only write invalidates the first snapshot"), Fixture.Snapshots == 2 && Opening.where == rpgwire::Cell(-9, 10));
    TestTrue(TEXT("cuts are independent and complete, including a same-id run"), Opening.record_after == "E" && Opening.story_after == "B" &&
        Opening.record.size() == 3 && Opening.story.size() == 3 && Opening.story[0].id == "A" && Opening.story[1].id == "A" && Opening.story[2].id == "B");
    TestTrue(TEXT("retained delivery is history"), Opening.story.size() == 3 && Opening.story[0].catch_up && Opening.story[2].catch_up);
    TestTrue(TEXT("layout and identity come from the same authenticated snapshot"), Opening.atlas.cells == std::vector<rpgwire::Cell>{{-9,0}} &&
        Opening.roster.size() == 1 && Opening.roster[0].id == "me");

    std::vector<std::string> Stories, Records;
    std::string Invalidated;
    std::mutex Mutex;
    std::condition_variable Delivered;
    bool StoryEnded = false, RecordEnded = false;
    rpgwire::StoryReader Reader(Session, "run", "me", Opening.story_after, [&](const rpgwire::Act& Act) {
        const std::lock_guard<std::mutex> Lock(Mutex); Stories.push_back((Act.catch_up ? "history:" : "new:") + Act.id);
    }, [&](const std::string& Why) {
        const std::lock_guard<std::mutex> Lock(Mutex); Invalidated = Why; StoryEnded = true; Delivered.notify_one();
    });
    rpgwire::RecordStream Record({Address, "run", "player", "me", Opening.record_after}, [&](const rpgwire::RecordBeat& Beat) {
        const std::lock_guard<std::mutex> Lock(Mutex); Records.push_back(Beat.id);
    }, [&](const rpgwire::StreamEnd&) {
        const std::lock_guard<std::mutex> Lock(Mutex); RecordEnded = true; Delivered.notify_one();
    });
    {
        std::unique_lock<std::mutex> Lock(Mutex);
        TestTrue(TEXT("both suffixes delivered"), Delivered.wait_for(Lock, std::chrono::seconds(5), [&] { return StoryEnded && RecordEnded; }));
    }
    Reader.Stop(); Record.Stop();
    TestTrue(TEXT("story resumes after whole runs; a lag does not demote live acts, a restart refuses replay"),
        Stories == std::vector<std::string>{"new:F", "new:F", "new:G"} && Invalidated == "Story restarted");
    TestTrue(TEXT("record resumes after the whole-record cut, not the visible story id"), Records == std::vector<std::string>{"F"});

    Fixture.MissingWhere = true;
    rpgwire::SeatOpening Missing;
    TestFalse(TEXT("missing Where is not treated as origin or reconstructed from record"), Session.OpenSeat("run", "me", &Missing, &Error));
    TestFalse(TEXT("a failed opening publishes no placement"), Missing.where.has_value());

    Fixture.MissingWhere = false;
    Fixture.Churn = true;
    const int Before = Fixture.Snapshots;
    TestFalse(TEXT("a busy cut fails closed after bounded retries"), Session.OpenSeat("run", "me", &Missing, &Error));
    TestTrue(TEXT("churn never publishes a position or spins forever"), !Missing.where && Fixture.Snapshots == Before + 4 &&
        Error.find("did not hold still") != std::string::npos);
    Server->Shutdown(); Server->Wait();
    return !HasAnyErrors();
}
#endif
