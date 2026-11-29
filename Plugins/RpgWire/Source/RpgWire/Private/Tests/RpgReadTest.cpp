#if WITH_DEV_AUTOMATION_TESTS
#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"
#include "RpgRead.h"
#include "dnd5e/api/session/v1alpha1/types.pb.h"
#include "dnd5e/api/session/v1alpha2/act.pb.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRpgReadDeclarationTest, "RpgWire.Read.ReadDeclarationCarriesAbilityTargetAndSpeakOptions", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRpgReadDeclarationTest::RunTest(const FString& Parameters)
{
    namespace v1 = dnd5e::api::session::v1alpha1;
    v1::Declaration Input;
    Input.mutable_ability()->set_ref("test:ability:help");
    Input.mutable_ability()->set_name("Help");
    Input.set_target_kind(v1::TARGET_KIND_MEMBER);
    auto* Option = Input.add_speak_options();
    Option->set_prop_id("altar");
    Option->set_option_id("ask");
    Option->set_line("Who built this?");
    Option->set_revision(4294967297ULL);
    Option->set_pending(true);
    Option->set_available(true);
    const auto Row = rpgwire::ReadDeclaration(Input);
    TestTrue(TEXT("authored ability"), Row.ability_ref == "test:ability:help" && Row.ability_name == "Help");
    TestTrue(TEXT("target kind"), Row.target_kind == v1::TARGET_KIND_MEMBER);
    if (!TestTrue(TEXT("option carried"), Row.speak_options.size() == 1)) return false;
    const auto& Read = Row.speak_options.front();
    TestTrue(TEXT("target, selector, line and revision preserved"), Read.target == "altar" && Read.is_prop &&
        Read.option_id == "ask" && Read.line == "Who built this?" && Read.revision == 4294967297ULL);
    TestTrue(TEXT("pending is independent of availability"), Read.pending && Read.available);
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRpgReadMemberTest, "RpgWire.Read.AMembersEveryFieldComesFromTheWire", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRpgReadMemberTest::RunTest(const FString& Parameters)
{
    namespace v1 = dnd5e::api::session::v1alpha1;
    v1::PublicMemberInfo wire;
    wire.set_id("subject-id"); wire.set_kind(v1::MEMBER_KIND_WORLD); wire.set_name("subject-name");
    wire.set_monster_ref("monster-ref"); wire.set_class_ref("class-ref"); wire.set_faction("faction-word");
    rpgwire::Member out;
    rpgwire::ReadMember(wire, out);
    TestTrue(TEXT("id"), out.id == "subject-id");
    TestTrue(TEXT("kind"), out.kind == rpgwire::Member::Kind::World);
    TestTrue(TEXT("name"), out.name == "subject-name");
    TestTrue(TEXT("monster ref"), out.monster_ref == "monster-ref");
    TestTrue(TEXT("class ref"), out.class_ref == "class-ref");
    TestTrue(TEXT("faction"), out.faction == "faction-word");
    return !HasAnyErrors();
}

// An absent field is observably different from a carried empty ref.
template <typename T>
static bool HasExactAppearance(const T& Member, const char* Expected)
{
    if constexpr (requires { Member.appearance_ref; })
        return Member.appearance_ref == Expected;
    return false;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRpgReadAppearanceTest, "RpgWire.Read.ReadMemberCarriesAppearanceRef", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRpgReadAppearanceTest::RunTest(const FString& Parameters)
{
    dnd5e::api::session::v1alpha1::PublicMemberInfo Wire;
    rpgwire::Member Member;
    Wire.set_appearance_ref("dnd5e:npcs:kingdom:merchant-01");
    rpgwire::ReadMember(Wire, Member);
    TestTrue(TEXT("exact ref travels from the wire"), HasExactAppearance(Member, "dnd5e:npcs:kingdom:merchant-01"));
    Wire.clear_appearance_ref();
    rpgwire::ReadMember(Wire, Member);
    TestTrue(TEXT("an absent wire ref clears the member ref"), HasExactAppearance(Member, ""));
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRpgReadSightingTest, "RpgWire.Read.ASightingsEveryFieldComesFromTheWire", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRpgReadSightingTest::RunTest(const FString& Parameters)
{
    namespace v1 = dnd5e::api::session::v1alpha1;
    v1::Sighting wire;
    wire.set_subject("subject-id"); wire.set_name("subject-name"); wire.set_kind(v1::MEMBER_KIND_MONSTER); wire.set_stance("allied");
    wire.mutable_seen()->mutable_position()->set_x(-3); wire.mutable_seen()->mutable_position()->set_y(7); wire.mutable_seen()->set_standing(v1::STANDING_DOWNED);
    rpgwire::Sighting out;
    rpgwire::ReadSighting(wire, out);
    TestTrue(TEXT("subject"), out.id == "subject-id");
    TestTrue(TEXT("name"), out.name == "subject-name");
    TestTrue(TEXT("kind"), out.kind == rpgwire::Member::Kind::Monster);
    TestTrue(TEXT("stance"), out.stance == "allied");
    TestTrue(TEXT("cell"), out.cell == rpgwire::Cell(-3, 7));
    TestTrue(TEXT("present cell"), out.has_position);
    TestEqual(TEXT("standing"), out.standing, 2);
    v1::Sighting empty;
    rpgwire::Sighting emptyOut;
    rpgwire::ReadSighting(empty, emptyOut);
    TestTrue(TEXT("empty stance"), emptyOut.stance.empty());
    TestFalse(TEXT("known-of has no position"), emptyOut.has_position);
    empty.mutable_seen()->mutable_position();
    rpgwire::ReadSighting(empty, emptyOut);
    TestTrue(TEXT("origin is a present position"), emptyOut.has_position && emptyOut.cell == rpgwire::Cell(0, 0));
    TestEqual(TEXT("unknown standing"), emptyOut.standing, 0);
    return !HasAnyErrors();
}

namespace story = dnd5e::api::session::v1alpha2;

#define RPG_ACT_READ_TEST(Class, Name) \
    IMPLEMENT_SIMPLE_AUTOMATION_TEST(Class, "RpgWire.Read." Name, \
        EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

RPG_ACT_READ_TEST(FReadActWords, "ReadActCarriesTheVerbAndTheWords")
bool FReadActWords::RunTest(const FString& Parameters)
{
    story::Act wire;
    wire.set_verb("speech");
    wire.mutable_table_answer()->set_narration("The brass latch clicks.");
    rpgwire::Act out;
    rpgwire::ReadAct(wire, out);
    TestTrue(TEXT("verb is carried verbatim"), out.verb == "speech");
    TestTrue(TEXT("words are carried verbatim"), out.words == "The brass latch clicks.");
    return !HasAnyErrors();
}

RPG_ACT_READ_TEST(FReadActRefusal, "ReadActCarriesRefusal")
bool FReadActRefusal::RunTest(const FString& Parameters)
{
    story::Act wire;
    wire.set_refused(true);
    wire.set_refusal("unknown beat");
    rpgwire::Act out;
    rpgwire::ReadAct(wire, out);
    TestTrue(TEXT("refused"), out.refused);
    TestTrue(TEXT("refusal is carried verbatim"), out.refusal == "unknown beat");
    return !HasAnyErrors();
}

RPG_ACT_READ_TEST(FReadActRoster, "ReadActNamesTheSubjectFromTheRoster")
bool FReadActRoster::RunTest(const FString& Parameters)
{
    story::Act wire;
    auto* mover = wire.mutable_walk()->mutable_mover();
    mover->set_id("actor-1");
    rpgwire::Act out;
    rpgwire::ReadAct(wire, out);
    TestTrue(TEXT("subject id is carried"), out.subject == "actor-1");
    TestTrue(TEXT("no roster entry, no name"), out.subject_name.empty());
    rpgwire::Member member;
    member.id = "actor-1";
    member.name = "Roster Name";
    rpgwire::ReadAct(wire, out, {member});
    TestTrue(TEXT("name comes only from the roster"), out.subject_name == "Roster Name");
    return !HasAnyErrors();
}
#endif

#if WITH_DEV_AUTOMATION_TESTS
#include "dnd5e/api/lobby/v1alpha1/service.pb.h"
#include "dnd5e/api/v1alpha1/character.pb.h"

#define RPG_LOBBY_READER(Test, Name) \
    IMPLEMENT_SIMPLE_AUTOMATION_TEST(Test, "RpgWire.Read." Name, EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter) \
    bool Test::RunTest(const FString& Parameters)

RPG_LOBBY_READER(FRpgReadCharacterTest, "ReadCharacterCarriesNameAndRefs")
{
    namespace pb = dnd5e::api::v1alpha1;
    pb::Character wire;
    wire.set_id("hero"); wire.set_name("Alice"); wire.set_level(2);
    wire.set_class_(pb::CLASS_FIGHTER); wire.set_race(pb::RACE_HUMAN);
    const auto value = rpgwire::ReadCharacter(wire);
    TestTrue(TEXT("identity and level"), value.id == "hero" && value.name == "Alice" && value.level == 2);
    TestTrue(TEXT("wire enums"), value.class_ref == "CLASS_FIGHTER" && value.race_ref == "RACE_HUMAN");
    return !HasAnyErrors();
}
RPG_LOBBY_READER(FRpgReadLobbyMemberTest, "ReadLobbyMemberCarriesHostReadyConnected")
{
    dnd5e::api::lobby::v1alpha1::LobbyMember wire;
    wire.set_player_id("host"); wire.set_character_id("hero"); wire.set_character_name("Alice");
    wire.set_is_host(true); wire.set_is_ready(false); wire.set_is_connected(true);
    const auto value = rpgwire::ReadLobbyMember(wire);
    TestTrue(TEXT("identity"), value.player == "host" && value.character == "hero" && value.name == "Alice");
    TestTrue(TEXT("distinct flags"), value.host && !value.ready && value.connected);
    return !HasAnyErrors();
}
RPG_LOBBY_READER(FRpgReadDungeonTest, "ReadDungeonCarriesKeyAndName")
{
    dnd5e::api::lobby::v1alpha1::DungeonSummary wire;
    wire.set_key("castle"); wire.set_name("The Castle");
    const auto value = rpgwire::ReadDungeon(wire);
    TestTrue(TEXT("key and name"), value.key == "castle" && value.name == "The Castle");
    return !HasAnyErrors();
}
#undef RPG_LOBBY_READER
#endif
