#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "RpgSession.h"
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <grpcpp/grpcpp.h>
#include "dnd5e/api/session/v1alpha2/story_service.grpc.pb.h"

namespace
{
namespace pb = dnd5e::api::session::v1alpha2;
class FStoryFixture final : public pb::StoryService::Service
{
public:
    std::vector<std::string> Calls;
    grpc::Status GetStory(grpc::ServerContext*, const pb::GetStoryRequest* Req, pb::GetStoryResponse* Page) override
    {
        const auto& After = Req->after_id(); Calls.push_back("page:" + After);
        if (After.empty() && Calls.size() == 1)
        {
            Page->add_acts()->set_id("A"); Page->add_acts()->set_id("A"); Page->set_more(true);
        }
        else if (After == "A") Page->add_acts()->set_id("B");
        else if (After == "C") { Page->set_restarted(true); Page->add_acts()->set_id("D"); }
        // Following a stream retention reset the new history may be empty.
        return grpc::Status::OK;
    }
    grpc::Status StreamEvents(grpc::ServerContext*, const pb::StreamEventsRequest* Req, grpc::ServerWriter<pb::StreamEventsResponse>* Writer) override
    {
        const auto& After = Req->after_id(); Calls.push_back("stream:" + After);
        pb::StreamEventsResponse Msg;
        if (After == "B")
        {
            Msg.mutable_act()->set_id("C"); Msg.mutable_act()->set_run_end(true); Writer->Write(Msg);
            Msg.mutable_lagged()->set_last_id("C"); Writer->Write(Msg);
        }
        else if (After == "D")
        {
            Msg.mutable_restarted(); Writer->Write(Msg);
            Msg.mutable_act()->set_id("stale"); Msg.mutable_act()->set_run_end(true); Writer->Write(Msg);
        }
        else { Msg.mutable_act()->set_id("E"); Msg.mutable_act()->set_run_end(true); Writer->Write(Msg); }
        return grpc::Status::OK;
    }
};
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryCatchUpTest,"RpgWire.Read.StoryPagesThenStreamsAfterWholeRuns",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FStoryCatchUpTest::RunTest(const FString&)
{
    FStoryFixture Fixture; grpc::ServerBuilder Builder; int Port=0;
    Builder.AddListeningPort("127.0.0.1:0",grpc::InsecureServerCredentials(),&Port); Builder.RegisterService(&Fixture);
    auto Server=Builder.BuildAndStart(); if (!TestTrue(TEXT("fixture listens"),Server && Port>0)) return false;
    rpgwire::Session Session({"127.0.0.1:"+std::to_string(Port),"test"});
    std::vector<std::string> Seen; std::mutex Mutex; std::condition_variable Delivered; bool End=false;
    rpgwire::StoryReader Reader(Session,"run","member",{},[&](const rpgwire::Act& Act){
        const std::lock_guard<std::mutex> Lock(Mutex); Seen.push_back((Act.catch_up ? "history:" : "new:")+Act.id);
        if (Act.id=="E") { End=true; Delivered.notify_one(); }
    },[&]{ const std::lock_guard<std::mutex> Lock(Mutex); Seen.push_back("reset"); });
    { std::unique_lock<std::mutex> Lock(Mutex); Delivered.wait_for(Lock,std::chrono::seconds(5),[&]{ return End; }); }
    Reader.Stop(); Server->Shutdown(); Server->Wait();
    TestTrue(TEXT("page on join and recovery; stream from exact cursor"),Fixture.Calls==std::vector<std::string>{"page:","page:A","stream:B","page:C","stream:D","page:","stream:"});
    TestTrue(TEXT("page siblings both preserved; stale stream discarded; gap act delivered once"),Seen==std::vector<std::string>{"history:A","history:A","history:B","new:C","reset","history:D","reset","new:E"});
    return !HasAnyErrors();
}
#endif
