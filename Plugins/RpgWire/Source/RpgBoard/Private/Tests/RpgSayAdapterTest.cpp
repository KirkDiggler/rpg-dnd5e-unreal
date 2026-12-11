#include "RpgSayAdapter.h"
#include "RpgSession.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRpgSayAdapterTest, "RpgBoard.Say.AdapterCurrentOffer",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRpgSayAdapterTest::RunTest(const FString&)
{
    rpgwire::Afforded Offer{1, {
        {"free",10,0,false,"no free speech",{},{{"door","ask","Who's there?",7,true}}},
        {"checked",10,0,true,{}, {},{{"bench","ask","How long?",9,true}, {"lost","ask","Hello?",1,true}, {"bench","wait","Waiting",10,false,true}}}
    }};
    const TMap<FString,FString> Drawn{{TEXT("door"),TEXT("Guard")},{TEXT("bench"),TEXT("Guard")}};
    auto View = FRpgSayAdapter::Project(Offer, Drawn, TEXT("bench"));
    const FRpgLineChoice Bench{TEXT("bench"),TEXT("ask"),TEXT("How long?"),9,true};
    TestTrue(TEXT("available declaration wins over withheld one"), View.Button && View.Button->bEnabled && View.Button->Reason.IsEmpty());
    TestTrue(TEXT("only the drawn enabled or pending guard is browsable"), View.TargetRows == TArray<FRpgTargetRow>{{TEXT("bench"),TEXT("Guard")}});
    TestTrue(TEXT("pending stays visible but disabled"), View.Choices.Num()==2 && View.Choices[0]==Bench && !View.Choices[1].bEnabled);
    TestTrue(TEXT("Reply requires a drawn enabled non-pending line"), View.ReplyMembers.Num()==1 && View.ReplyMembers.Contains(TEXT("bench")));
    auto Intent = FRpgSayAdapter::Choose(Offer, Drawn, TEXT("bench"), Bench);
    TestTrue(TEXT("intent carries exact offered member, id and revision"), Intent && Intent->member=="bench" && Intent->id=="ask" && Intent->revision==9);
    TestFalse(TEXT("mismatched selection"), FRpgSayAdapter::Choose(Offer, Drawn, TEXT("door"), Bench).IsSet());
    auto Stale=Bench; --Stale.Revision;
    TestFalse(TEXT("stale revision"), FRpgSayAdapter::Choose(Offer, Drawn, TEXT("bench"), Stale).IsSet());
    TestFalse(TEXT("pending line"), FRpgSayAdapter::Choose(Offer, Drawn, TEXT("bench"), View.Choices.Last()).IsSet());
    Offer.declarations[1].lines[2].enabled=true;
    auto EnabledPending=FRpgSayAdapter::Project(Offer, Drawn, TEXT("bench")).Choices.Last();
    TestTrue(TEXT("projection preserves the offered enabled bit"), EnabledPending.bEnabled);
    TestFalse(TEXT("even an enabled pending line cannot commit"), FRpgSayAdapter::Choose(Offer, Drawn, TEXT("bench"), EnabledPending).IsSet());
    Offer.declarations[1].lines[2].enabled=false;
    auto WrongId=Bench; WrongId.Id=TEXT("other");
    TestFalse(TEXT("wrong line id"), FRpgSayAdapter::Choose(Offer, Drawn, TEXT("bench"), WrongId).IsSet());
    auto NotDrawn=Drawn; NotDrawn.Remove(TEXT("bench"));
    TestFalse(TEXT("undrawn target"), FRpgSayAdapter::Choose(Offer, NotDrawn, TEXT("bench"), Bench).IsSet());
    Offer.declarations[1].lines[0].enabled=false;
    TestFalse(TEXT("withdrawn line"), FRpgSayAdapter::Choose(Offer, Drawn, TEXT("bench"), Bench).IsSet());
    TestFalse(TEXT("pending alone cannot reply"), FRpgSayAdapter::Project(Offer, Drawn, {}).ReplyMembers.Contains(TEXT("bench")));
    Offer.declarations[0].available=true;
    Offer.declarations[1].lines[0].enabled=true;
    View=FRpgSayAdapter::Project(Offer, Drawn, TEXT("door"));
    TestTrue(TEXT("declarations group targets once in offer order"), View.TargetRows==TArray<FRpgTargetRow>{{TEXT("door"),TEXT("Guard")},{TEXT("bench"),TEXT("Guard")}});
    TestTrue(TEXT("other same-named guard has its own line"), View.Choices.Num()==1 && View.Choices[0].Member==TEXT("door") && View.Choices[0].Id==TEXT("ask") && View.Choices[0].Revision==7);
    Offer.declarations[0].available=false;
    TestFalse(TEXT("withdrawing declaration invalidates old click"), FRpgSayAdapter::Choose(Offer, Drawn, TEXT("door"), FRpgLineChoice{TEXT("door"),TEXT("ask"),TEXT("Who's there?"),7,true}).IsSet());
    Offer.declarations.clear();
    TestFalse(TEXT("withdrawn offer has no button or intent"), FRpgSayAdapter::Project(Offer, Drawn, {}).Button.IsSet() || FRpgSayAdapter::Choose(Offer, Drawn, TEXT("bench"), Bench).IsSet());
    Offer.declarations.push_back({"no",10,0,false,"not your turn"});
    View=FRpgSayAdapter::Project(Offer, Drawn, {});
    TestTrue(TEXT("withheld reason survives"), View.Button && !View.Button->bEnabled && View.Button->Reason==TEXT("not your turn"));
    return !HasAnyErrors();
}
#endif
