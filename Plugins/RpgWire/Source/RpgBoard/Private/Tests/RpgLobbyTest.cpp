#if WITH_DEV_AUTOMATION_TESTS
#include "RpgLobbyModel.h"
#include "HAL/PlatformApplicationMisc.h"
#include "Misc/AutomationTest.h"

#define RPG_LOBBY_TEST(Test, Name) \
    IMPLEMENT_SIMPLE_AUTOMATION_TEST(Test, "RpgClient.RpgBoard.Lobby." Name, EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter) \
    bool Test::RunTest(const FString& Parameters)

RPG_LOBBY_TEST(FRpgLobbyDraftTest, "DraftAsksOnlyWhatValidationRequires")
{
    FRpgLobbyModel Model;
    Model.Draft.bValidationKnown = true;
    Model.Draft.Missing = {TEXT("race")};
    TestTrue(TEXT("only the missing field"), Model.DraftFields() == TArray<FString>{TEXT("race")});
    Model.Draft.Missing.Reset();
    TestTrue(TEXT("nothing required"), Model.DraftFields().IsEmpty());
    return !HasAnyErrors();
}
RPG_LOBBY_TEST(FRpgLobbyChoicesTest, "DraftFormShowsTheChoicesTheEngineNames")
{
    FRpgLobbyDraft Draft;
    Draft.Race = TEXT("RACE_HUMAN");
    Draft.Races = {{{TEXT("RACE_HUMAN"), TEXT("Human")},
        {{TEXT("human-languages"), TEXT("Bonus language"), TEXT("LANGUAGES"), 1, {{TEXT("ORC"), TEXT("Orc")}}}}}};
    Draft.ReadRefusal(TEXT("draft is incomplete - missing: [name race selection or race choices ability scores] (progress: 0%)"));
    TestEqual(TEXT("race choices live inside race"), Draft.VisibleChoices(TEXT("race")).Num(), 1);
    TestTrue(TEXT("follows engine order"), Draft.Missing == TArray<FString>{TEXT("name"), TEXT("race"), TEXT("ability scores")});
    Draft.ReadRefusal(TEXT("draft is incomplete - missing: [name ability scores] (progress: 0%)"));
    TestTrue(TEXT("no race choices when the engine does not ask"), Draft.VisibleChoices(TEXT("race")).IsEmpty());
    return !HasAnyErrors();
}
RPG_LOBBY_TEST(FRpgLobbyCharacterTest, "CharacterSelectListsCharacters")
{
    auto* Lobby = NewObject<URpgLobby>();
    bool bPublished = false;
    Lobby->OnLobby = [this, &bPublished](const FRpgLobbyModel& Model) {
        bPublished = true;
        TestTrue(TEXT("character screen shows the actual id and name"), Model.Screen == ERpgLobbyScreen::Characters &&
            Model.Characters.Num() == 1 && Model.Characters[0].Id == TEXT("c1") && Model.Characters[0].Name == TEXT("Alice"));
    };
    Lobby->SetCharacters({{TEXT("c1"), TEXT("Alice"), TEXT("CLASS_FIGHTER"), TEXT("RACE_HUMAN"), 1}});
    TestTrue(TEXT("select is published"), bPublished);
    return !HasAnyErrors();
}
RPG_LOBBY_TEST(FRpgLobbyStartTest, "StartIsHostOnlyAndAllReady")
{
    FRpgLobbyModel Model;
    Model.Host = TEXT("host"); Model.Player = TEXT("guest"); Model.ChosenDungeon = TEXT("castle");
    Model.bStreaming = true;
    Model.Members.Add({TEXT("host"), TEXT("c"), TEXT("Alice"), true, true, true});
    Model.Members.Add({TEXT("guest"), TEXT("g"), TEXT("Bob"), false, true, true});
    TestEqual(TEXT("guest cannot start even when everyone is ready"), Model.StartRefusal(), FString(TEXT("only the host can start the encounter")));
    Model.Player = Model.Host;
    Model.Members[1].bReady = false;
    TestEqual(TEXT("host cannot start when a guest is unready"), Model.StartRefusal(), FString(TEXT("not all members are ready")));
    Model.Members[1].bReady = true;
    TestTrue(TEXT("all-ready host can start"), Model.StartRefusal().IsEmpty());
    return !HasAnyErrors();
}
RPG_LOBBY_TEST(FRpgLobbySeatTest, "EncounterIdSeatsThePlay")
{
    auto* Lobby = NewObject<URpgLobby>();
    Lobby->Connection.Address = TEXT("dev:1"); Lobby->Connection.Player = TEXT("host");
    Lobby->State.SelectedCharacter = TEXT("character_17");
    int32 HandOffs = 0;
    Lobby->OnSeat = [this, &HandOffs](const FRpgTarget& Target) {
        ++HandOffs;
        TestTrue(TEXT("lobby carries the encounter and character exactly"), Target.Session == TEXT("run_22") &&
            Target.Member == TEXT("character_17") && Target.Address == TEXT("dev:1") && Target.Player == TEXT("host"));
    };
    Lobby->HandOff(TEXT("run_22"));
    Lobby->HandOff(TEXT("run_22"));
    TestEqual(TEXT("RPC plus stream start only hands off once"), HandOffs, 1);
    return !HasAnyErrors();
}
RPG_LOBBY_TEST(FRpgLobbyClipboardTest, "CopyCodePutsTheCodeOnTheClipboard")
{
    auto* Lobby = NewObject<URpgLobby>();
    Lobby->State.Code = TEXT("join_test_code");
#if PLATFORM_LINUX
    // NullRHI skips the platform's normal SDL video initialization, and
    // ClipboardCopy deliberately does nothing until video is initialized.
    if (!TestTrue(TEXT("SDL clipboard is available"), FPlatformApplicationMisc::InitSDL())) return false;
#endif
    FString Previous, Code;
    FPlatformApplicationMisc::ClipboardPaste(Previous);
    Lobby->CopyCode();
    FPlatformApplicationMisc::ClipboardPaste(Code);
    FPlatformApplicationMisc::ClipboardCopy(*Previous);
    TestEqual(TEXT("actual platform clipboard"), Code, FString(TEXT("join_test_code")));
    return !HasAnyErrors();
}
#undef RPG_LOBBY_TEST
#endif
