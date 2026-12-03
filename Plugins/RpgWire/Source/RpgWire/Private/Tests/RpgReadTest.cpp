#if WITH_DEV_AUTOMATION_TESTS
#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"
#include "RpgRead.h"
#include "dnd5e/api/session/v1alpha1/types.pb.h"
#include "dnd5e/api/session/v1alpha2/act.pb.h"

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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRpgReadFloorTest, "RpgWire.Read.FloorDiscoveryCarriesCellsAndWhoseKnowledgeItIs", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRpgReadFloorTest::RunTest(const FString& Parameters)
{
    namespace v2 = dnd5e::api::session::v1alpha2;
    v2::Act wire;
    auto* p = wire.mutable_perception(); p->set_sense(v2::SENSE_CELLS); p->mutable_observer()->set_id("me");
    auto* cell = p->mutable_cells()->add_regions()->add_cells(); cell->set_x(-4); cell->set_y(10);
    p->mutable_cells()->add_scenery()->set_x(1);
    rpgwire::Act out; rpgwire::ReadAct(wire, out);
    const std::vector<rpgwire::Cell> expected{{-4,10},{1,0}};
    TestTrue(TEXT("region floor and scenery are carried with the personal observation"), out.floor && out.floor->IsOwn("me") && out.floor->cells == expected);
    p->mutable_observer()->set_id("friend"); wire.mutable_perceived()->add_via()->set_id("friend");
    rpgwire::ReadAct(wire, out);
    TestTrue(TEXT("shared carries provenance but grants no floor, even by observer match alone"), out.floor && out.floor->via == std::vector<std::string>{"friend"} && !out.floor->IsOwn("me") && !out.floor->IsOwn("friend"));
    wire.clear_perceived(); rpgwire::ReadAct(wire, out);
    TestTrue(TEXT("a different observer is never personal knowledge"), out.floor && !out.floor->IsOwn("me"));
    p->clear_cells(); p->set_sense(v2::SENSE_REVEAL); p->mutable_revealed()->add_cells()->set_y(8);
    rpgwire::ReadAct(wire, out);
    TestTrue(TEXT("a secret's disclosed floor is not lost"), out.floor && out.floor->cells == std::vector<rpgwire::Cell>{{0,8}});
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAttackCheckFallTest, "RpgWire.Read.AttackCheckAndExplicitFall", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAttackCheckFallTest::RunTest(const FString&)
{
    namespace v2 = dnd5e::api::session::v1alpha2;
    v2::Act wire; wire.set_act("attack:one");
    auto* swing = wire.mutable_attack(); swing->mutable_to()->set_id("gate-1");
    swing->set_outcome(v2::ATTACK_OUTCOME_HIT); swing->set_damage(4);
    auto* roll = swing->mutable_roll(); roll->set_total(20); roll->set_against(13); roll->add_dice(15);
    rpgwire::Act out; rpgwire::ReadAct(wire,out);
    TestTrue(TEXT("the card and reader get structured swing facts"), out.check && out.check->against == 13 && out.check->total == 20 && out.check->faces == std::vector<int>{15} && out.damage == 4 && out.detail == "hit");
    swing->clear_roll(); swing->set_outcome(v2::ATTACK_OUTCOME_WARDED); rpgwire::ReadAct(wire,out);
    TestTrue(TEXT("a ward is not a miss or a zero attack roll"), !out.check && !out.damage && out.detail == "warded");
    auto* state = wire.mutable_state(); state->set_change(v2::STATE_KIND_DOWNED); state->mutable_party()->set_id("gate-1"); state->mutable_downed();
    rpgwire::ReadAct(wire,out); TestTrue(TEXT("a separate disclosed fall keeps cause and who"), out.display == rpgwire::Act::Kind::Fall && out.act == "attack:one" && out.subject == "gate-1");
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
    wire.set_channel("sight"); wire.add_current_via("sight");
    rpgwire::ReadSighting(wire, out);
    TestTrue(TEXT("sight is currently supplied"), out.current_sight);
    wire.clear_current_via();
    rpgwire::ReadSighting(wire, out);
    TestTrue(TEXT("held pose is not a live target"), !out.current_sight && out.has_position);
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

RPG_ACT_READ_TEST(FMarchRead, "ScreenWordsAndRelocationBelongToTheDeliveredSeat")
bool FMarchRead::RunTest(const FString&)
{
    story::Act wire;
    auto* show = wire.mutable_show();
    show->mutable_member()->set_id("bard"); show->set_show(story::SHOW_KIND_WORDS);
    show->set_words("The guards march you to the cells.");
    rpgwire::Act out; rpgwire::ReadAct(wire, out);
    TestTrue(TEXT("screen words retain recipient and exact text"), out.subject == "bard" && out.words == show->words());
    using Kind = rpgwire::Act::Kind;
    TestTrue(TEXT("screen words are a distinct cue"), out.display == Kind::ScreenWords);
    show->set_show(story::SHOW_KIND_FADE_OUT); rpgwire::ReadAct(wire, out);
    TestTrue(TEXT("fade out is not words"), out.display == Kind::FadeOut && out.words.empty());
    show->set_show(story::SHOW_KIND_FADE_IN); rpgwire::ReadAct(wire, out);
    TestTrue(TEXT("return to the scene"), out.display == Kind::FadeIn);
    auto* move = wire.mutable_relocate(); move->mutable_mover()->set_id("bard");
    move->set_end(story::RELOCATE_END_BOTH); move->set_words("A distant tower.");
    move->mutable_from()->set_y(4); move->mutable_to()->set_x(-9);
    rpgwire::ReadAct(wire, out);
    TestTrue(TEXT("a standalone relocation can carry the mover's own words"), out.subject == "bard" && out.words == move->words());
    using End = rpgwire::Relocation::End;
    using Pos = rpgwire::Relocation::Position;
    TestTrue(TEXT("both disclosed cells, not a walk"), out.display == Kind::Relocate && out.relocation && out.relocation->end == End::Both && out.relocation->from == Pos(0,4) && out.relocation->to == Pos(-9,0));
    move->set_end(story::RELOCATE_END_LEFT); move->clear_words(); rpgwire::ReadAct(wire, out);
    TestTrue(TEXT("left discloses no destination"), out.relocation && out.relocation->end == End::Left && out.relocation->from == Pos(0,4) && !out.relocation->to && out.words.empty());
    move->set_end(story::RELOCATE_END_ARRIVED); move->clear_from(); move->mutable_to()->Clear(); rpgwire::ReadAct(wire, out);
    TestTrue(TEXT("arrived at origin, departure unknown"), out.relocation && out.relocation->end == End::Arrived && !out.relocation->from && out.relocation->to == Pos(0,0));
    move->clear_to(); rpgwire::ReadAct(wire, out);
    TestTrue(TEXT("a missing destination is not the origin"), out.relocation && !out.relocation->to);
    return !HasAnyErrors();
}

template<class T>
static bool HasSpeechCheck(const T& act)
{
    if constexpr (requires { act.check; })
        return act.check && act.check->label == "persuasion" && act.check->total == 6 &&
            act.check->against == 5 && act.check->beaten == true && act.check->expression == "1d20+2" &&
            act.check->faces == std::vector<int>{4} && act.check->modifiers.size() == 1 &&
            act.check->modifiers[0].first == "Charisma" && act.check->modifiers[0].second == 2;
    return false;
}
RPG_ACT_READ_TEST(FSpeechCheck, "SpeechCheckPreservesPresenceAndBreakdown")
bool FSpeechCheck::RunTest(const FString& Parameters)
{
    story::Act wire;
    auto* speech = wire.mutable_speech();
    speech->mutable_speaker()->set_id("alice"); speech->set_skill("persuasion");
    auto* roll = speech->mutable_roll(); roll->set_total(6); roll->set_against(5); roll->set_beaten(true);
    roll->set_expression("1d20+2"); roll->add_dice(4); auto* mod = roll->add_modifiers();
    mod->set_source("Charisma"); mod->set_value(2);
    rpgwire::Act out; rpgwire::ReadAct(wire, out);
    TestTrue(TEXT("disclosed check can be rendered without parsing the headline"), HasSpeechCheck(out));
    speech->clear_speaker(); rpgwire::ReadAct(wire, out);
    TestTrue(TEXT("an unidentified voice does not acquire a name or roll breakdown"),
        out.subject_name.empty() && !out.check && out.roll_line == "someone rolled 6");
    speech->clear_roll(); rpgwire::ReadAct(wire, out);
    TestTrue(TEXT("no previous check survives an absent roll"), !out.check && out.roll_line.empty());
    return !HasAnyErrors();
}
template<class D> static bool KeepsOfferedLine(const D& wire)
{
    using namespace rpgwire;
    if constexpr (requires { ReadDeclaration(wire); })
    {
        const auto row = ReadDeclaration(wire);
        return row.lines.size() == 1 && row.lines[0].member == "p" && row.lines[0].id == "tonight" &&
            row.lines[0].revision == 23 && row.lines[0].text == "What news?" && row.lines[0].pending && !row.lines[0].enabled;
    }
    return false;
}
RPG_ACT_READ_TEST(FOfferedLine, "OfferedLineKeepsItsTargetAndRevision")
bool FOfferedLine::RunTest(const FString& Parameters)
{
    dnd5e::api::session::v1alpha1::Declaration row;
    auto* line = row.add_speak_options(); line->set_member_id("p"); line->set_option_id("tonight");
    line->set_line("What news?"); line->set_revision(23); line->set_available(true); line->set_pending(true);
    row.add_speak_options()->set_prop_id("altar");
    return TestTrue(TEXT("member menu keeps the exact tuple but never enables a pending option"), KeepsOfferedLine(row));
}

template<class D> static bool ChangesWithFocus(const D& row)
{
    if constexpr (requires { row.Focus("captain"); })
    {
        const auto a = row.Focus("captain"), b = row.Focus("guard");
        return row.details.size()==1 && row.details.front().second=="5 ft" &&
            a.actor.size()==2 && a.actor[1].id=="other" && a.actor[1].benefit=="+2 damage" && a.actor[0].benefit.empty() && a.actor[0].reason=="Needs advantage" &&
            a.actor[0].participation==2 && a.held.size()==1 && a.held[0].name=="Ward" &&
            a.why=="Too far" && b.why.empty() && b.actor.size()==2 && b.actor[0].benefit=="+1d6 damage" && b.held.empty() &&
            a.candidateAvailable==false && b.candidateAvailable==true && !row.Focus("unknown").candidateAvailable.has_value();
    }
    return false;
}
RPG_ACT_READ_TEST(FFocusedActionInfo, "FocusedActionInformation")
bool FFocusedActionInfo::RunTest(const FString&)
{
    namespace pb = dnd5e::api::session::v1alpha1;
    pb::Declaration offer;
    auto* fact=offer.mutable_information()->add_details(); fact->set_label("Reach"); fact->set_value("5 ft");
    auto* actor=offer.add_effects(); actor->set_id("opaque"); actor->set_benefit("+1d6 damage"); actor->set_participation(pb::EFFECT_PARTICIPATION_LATER_CHOICE);
    auto* other=offer.add_effects(); other->set_id("other"); other->set_benefit("+2 damage");
    auto* cap=offer.add_candidates(); cap->set_member("captain"); cap->mutable_why()->set_text("Too far");
    auto* answer=cap->add_effects(); answer->set_id("opaque"); answer->set_reason("Needs advantage"); answer->set_state(pb::EFFECT_STATE_DEPENDS);
    cap->add_held_effects()->set_name("Ward");
    auto* guard=offer.add_candidates(); guard->set_member("guard"); guard->set_available(true);
    return TestTrue(TEXT("focus replaces only matching answers; target holdings and gate stay separate"),ChangesWithFocus(rpgwire::ReadDeclaration(offer)));
}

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

template <typename T> static bool GenericHearing(const T& Act)
{
    if constexpr (requires { Act.generic_hearing; }) return Act.generic_hearing;
    return false;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FReadHearingFilterTest, "RpgWire.Read.GenericHearingIsASeatFact", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FReadHearingFilterTest::RunTest(const FString&)
{
    namespace v2=dnd5e::api::session::v1alpha2;
    v2::Act Wire; rpgwire::Act Out; auto* Speech=Wire.mutable_speech();
    Speech->set_loudness(v2::LOUDNESS_SHOUT); rpgwire::ReadAct(Wire,Out);
    TestTrue(TEXT("anonymous undisclosed speech is generic hearing"),GenericHearing(Out));
    Speech->set_words("Anonymous words"); rpgwire::ReadAct(Wire,Out);
    TestFalse(TEXT("anonymous disclosed words are not generic"),GenericHearing(Out));
    Speech->set_words(""); rpgwire::ReadAct(Wire,Out);
    TestFalse(TEXT("present empty words are not absent words"),GenericHearing(Out));
    Speech->clear_words(); Speech->mutable_speaker()->set_id("guard"); rpgwire::ReadAct(Wire,Out);
    TestFalse(TEXT("named speaker is not generic"),GenericHearing(Out));
    Speech->clear_speaker(); Speech->mutable_spoken_to()->set_id("me"); rpgwire::ReadAct(Wire,Out);
    TestFalse(TEXT("addressed speech is not generic"),GenericHearing(Out));
    Speech->clear_spoken_to(); Speech->mutable_roll()->set_total(12); rpgwire::ReadAct(Wire,Out);
    TestFalse(TEXT("disclosed roll is not generic"),GenericHearing(Out));
    auto* Stay=Wire.mutable_stay(); Stay->mutable_member()->set_id("guard"); Stay->set_cause("patrol:blocked"); Wire.set_verb("move"); rpgwire::ReadAct(Wire,Out);
    TestTrue(TEXT("non-wait stay is not classified as wait"),Out.display != rpgwire::Act::Kind::Stay);
    Stay->set_cause("encounter:intent:wait"); rpgwire::ReadAct(Wire,Out);
    TestTrue(TEXT("typed wait is classified as wait"),Out.display == rpgwire::Act::Kind::Stay);
    return !HasAnyErrors();
}
#endif
