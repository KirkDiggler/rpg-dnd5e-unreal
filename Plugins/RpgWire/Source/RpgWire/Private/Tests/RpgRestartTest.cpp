#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "RpgLobby.h"
#include "RpgRestartFlow.h"

namespace
{
// Fake the blocking transport only. Model the seat restriction and a lost Start reply.
struct RestartServer
{
    std::string room="first-lobby", run="old-run", seat="old-run";
    int abandons=0, creates=0, starts=0;
    bool solo=true, refuse=false, loseStart=false, loseAbandon=false;
    bool Active(std::string& l,std::string& r,std::string&) { l=room; r=run; return true; }
    bool Solo(const std::string& l,const std::string& c,std::string&) { return l==room && c=="mira" && solo; }
    bool GetSeat(const std::string&,std::string& out,std::string&) { out=seat; return true; }
    bool Abandon(const std::string& l,std::string&) { ++abandons; if(refuse || l!=room) return false; room=run=seat=""; return !loseAbandon; }
    bool CreateLobby(const std::string& c,rpgwire::LobbyRoom& out,std::string&) { ++creates; if(!seat.empty()||c!="mira") return false; out.id=room="new-lobby"; return true; }
    bool SetReady(const std::string& l,bool ready,std::string&) { return l==room && ready; }
    bool StartEncounter(const std::string& l,const std::string& d,std::string& out,std::string&) { ++starts; if(l!=room||d!="castle") return false; seat=run="new-run"; if(loseStart) return false; out=run; return true; }
};
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAbandonOnly,"RpgWire.Lobby.AbandonOnlyReturnsToSetup",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAbandonOnly::RunTest(const FString&)
{
    RestartServer server; std::string error;
    auto end = [&] { return rpgwire::EndSoloRun(server,"first-lobby","old-run","mira",error); };
    server.solo=false; TestFalse(TEXT("party is protected"), end()); server.solo=true;
    server.seat="elsewhere"; TestFalse(TEXT("stale character is protected"),end());
    server.seat=server.run="newer-run"; TestFalse(TEXT("changed encounter is protected"),end());
    TestEqual(TEXT("no destructive calls on mismatch"),server.abandons,0);
    server.seat=server.run="old-run";server.loseAbandon=true;
    TestTrue(TEXT("clear seat and lobby confirm even a lost acknowledgement"),end());
    TestTrue(TEXT("no replacement created or started"),server.abandons==1 && server.creates==0 && server.starts==0);
    // Even an OK acknowledgement cannot override either authoritative read.
    struct PartialAbandon : RestartServer
    {
        bool keepSeat=false;
        bool Abandon(const std::string&,std::string&) { if (keepSeat) { room.clear(); run.clear(); } else seat.clear(); return true; }
    };
    for (bool keepSeat : {false,true})
    {
        PartialAbandon partial; partial.keepSeat=keepSeat; error.clear();
        TestFalse(keepSeat ? TEXT("remaining seat blocks success") : TEXT("remaining room blocks success"),
            rpgwire::EndSoloRun(partial,"first-lobby","old-run","mira",error));
        TestTrue(TEXT("partial clear explains why setup is not resumed"),!error.empty());
    }
    return !HasAnyErrors();
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRestartSequence,"RpgWire.Lobby.RestartReconcilesTheSeatBeforeRetry",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FRestartSequence::RunTest(const FString&)
{
    using namespace rpgwire;
    RestartServer server; RestartTicket ticket{"old-run","mira","castle","first-lobby"}; std::string next,error;
    server.solo=false;
    TestFalse(TEXT("changed membership vetoes abandon"), AdvanceRestart(server,ticket,next,error));
    TestEqual(TEXT("no abandon for another party"),server.abandons,0);
    server.solo=true; server.refuse=true;
    TestFalse(TEXT("refusal stops the sequence"),AdvanceRestart(server,ticket,next,error));
    TestEqual(TEXT("no lobby created after refusal"),server.creates,0);
    server.refuse=false; server.loseStart=true;
    TestFalse(TEXT("lost start reply not treated as success"),AdvanceRestart(server,ticket,next,error));
    TestTrue(TEXT("retry recovers from authoritative state"),AdvanceRestart(server,ticket,next,error));
    TestTrue(TEXT("only the replacement returned"),next=="new-run" && server.creates==1 && server.starts==1 && server.abandons==2);
    return !HasAnyErrors();
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRestartWaitingRoomTest,"RpgWire.Lobby.UnknownWaitingLobbyNeedsExplicitRecovery",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FRestartWaitingRoomTest::RunTest(const FString&)
{
    using namespace rpgwire;
    RestartServer server; server.room="candidate"; server.seat.clear(); server.run.clear();
    RestartTicket ticket{"old-run","mira","castle","first-lobby"};
    ticket.abandoned = ticket.create_sent = true; // original ended but Create returned no replacement ID
    std::string next,error;
    TestFalse(TEXT("discovery of a waiting room alone must not start it"),AdvanceRestart(server,ticket,next,error));
    TestEqual(TEXT("nothing started without a decision"),server.starts,0);
    TestTrue(TEXT("explicit retry can use the same verified solo lobby"),AdvanceRestart(server,ticket,next,error));
    return TestTrue(TEXT("no second creation or abandonment"),server.creates==0 && server.abandons==0 && server.starts==1) && !HasAnyErrors();
}
#endif
