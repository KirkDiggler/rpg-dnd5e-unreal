#if WITH_DEV_AUTOMATION_TESTS

#include "CoreMinimal.h"
#include "RpgShow.h"

#include "Misc/AutomationTest.h"

namespace
{
    rpgwire::Act Show(rpgwire::Act::Kind Kind, const char* Member = "bard", const char* Words = "")
    {
        rpgwire::Act Act;
        Act.display = Kind;
        Act.subject = Member;
        Act.words = Words;
        return Act;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FShowPlaybackOrderTest, "RpgClient.Show.LivePrivateMarchFadesWordsRelocatesAndReturns",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FShowPlaybackOrderTest::RunTest(const FString&)
{
    FRpgShowPlayback Playback;
    TArray<FRpgShowStep> Relocated;
    const auto Advance = [&](float Seconds) {
        Playback.Tick(Seconds, 0.4f, 2.0f, [&Relocated](const FRpgShowStep& Step) { Relocated.Add(Step); return true; });
    };

    TestTrue(TEXT("fade out belongs to bard"), Playback.Enqueue(Show(rpgwire::Act::Kind::FadeOut)));
    TestTrue(TEXT("screen words remain a distinct cue"), Playback.Enqueue(Show(rpgwire::Act::Kind::ScreenWords, "bard", "The guards march you to the cells.")));
    auto Move = Show(rpgwire::Act::Kind::Relocate);
    Move.relocation.emplace();
    Move.relocation->end = rpgwire::Relocation::End::Both;
    Move.relocation->from.emplace(-3.0, 4.0);
    Move.relocation->to.emplace(-9.0, 10.0);
    TestTrue(TEXT("relocation keeps the moved identity"), Playback.Enqueue(Move));
    TestTrue(TEXT("fade in is queued after the relocation"), Playback.Enqueue(Show(rpgwire::Act::Kind::FadeIn)));

    Advance(0.1f);
    TestTrue(TEXT("fade out is a quarter toward black"), FMath::IsNearlyEqual(Playback.Frame().Fade, 0.25f) && !Playback.Frame().bWords);
    Advance(0.1f);
    TestTrue(TEXT("fade out reaches half black"), FMath::IsNearlyEqual(Playback.Frame().Fade, 0.5f) && !Playback.Frame().bWords);
    Advance(0.2f);
    TestTrue(TEXT("the authored words are readable on the black screen"), Playback.Frame().Fade == 1.f && Playback.Frame().bWords &&
        Playback.Frame().Words == TEXT("The guards march you to the cells.") && Relocated.IsEmpty());
    Advance(2.0f);
    TestTrue(TEXT("the move follows words and is not a walk"), Relocated.Num() == 1 && Relocated[0].Member == TEXT("bard") &&
        Relocated[0].Relocation && Relocated[0].Relocation->from == rpgwire::Relocation::Position(-3.0, 4.0) &&
        Relocated[0].Relocation->to == rpgwire::Relocation::Position(-9.0, 10.0) && Playback.Frame().Fade == 1.f && !Playback.Frame().bWords);
    Advance(0.1f);
    TestTrue(TEXT("fade in is three quarters black"), FMath::IsNearlyEqual(Playback.Frame().Fade, 0.75f) && !Playback.Frame().bWords);
    Advance(0.3f);
    TestTrue(TEXT("the live view returns only after the delivered fade in"), Playback.IsIdle() && Playback.Frame().Fade == 0.f && !Playback.Frame().bWords);
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FShowPlaybackDisclosureTest, "RpgClient.Show.CatchUpAndMissingEndpointsDoNotBecomeLiveDestinations",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FShowPlaybackDisclosureTest::RunTest(const FString&)
{
    FRpgShowPlayback Playback;
    auto OldWords = Show(rpgwire::Act::Kind::ScreenWords, "mover", "Already happened.");
    OldWords.catch_up = true;
    TestFalse(TEXT("retained words are history, never a fresh screen cue"), Playback.Enqueue(OldWords));
    auto OldMove = Show(rpgwire::Act::Kind::Relocate, "mover");
    OldMove.catch_up = true;
    OldMove.relocation.emplace();
    OldMove.relocation->end = rpgwire::Relocation::End::Both;
    OldMove.relocation->to.emplace(8.0, 9.0);
    TestFalse(TEXT("retained relocation does not backdate the board"), Playback.Enqueue(OldMove));

    auto Arrived = Show(rpgwire::Act::Kind::Relocate, "other-observer");
    Arrived.relocation.emplace();
    Arrived.relocation->end = rpgwire::Relocation::End::Arrived;
    TestTrue(TEXT("a live relocation with a missing endpoint is still distinct"), Playback.Enqueue(Arrived));
    TArray<FRpgShowStep> Relocated;
    Playback.Tick(0.f, 0.4f, 2.f, [&Relocated](const FRpgShowStep& Step) { Relocated.Add(Step); return true; });
    TestTrue(TEXT("the exact observer identity and absent destination survive"), Relocated.Num() == 1 && Relocated[0].Member == TEXT("other-observer") &&
        Relocated[0].Relocation && Relocated[0].Relocation->end == rpgwire::Relocation::End::Arrived && !Relocated[0].Relocation->from && !Relocated[0].Relocation->to);
    return !HasAnyErrors();
}

#endif // WITH_DEV_AUTOMATION_TESTS
