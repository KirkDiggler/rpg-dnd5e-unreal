#include "RpgRead.h"
#include "dnd5e/api/lobby/v1alpha1/service.pb.h"
#include "dnd5e/api/v1alpha1/character.pb.h"
#include "dnd5e/api/session/v1alpha1/types.pb.h"
#include "dnd5e/api/session/v1alpha2/act.pb.h"
#include <algorithm>

namespace rpgwire
{
namespace v1 = dnd5e::api::session::v1alpha1;
namespace
{
Member::Kind ReadKind(v1::MemberKind kind)
{
    switch (kind)
    {
        case v1::MEMBER_KIND_PLAYER: return Member::Kind::Player;
        case v1::MEMBER_KIND_MONSTER: return Member::Kind::Monster;
        case v1::MEMBER_KIND_WORLD: return Member::Kind::World;
        default: return Member::Kind::Unspecified;
    }
}
}
Declaration ReadDeclaration(const v1::Declaration& wire)
{
    Declaration row{wire.id(), int(wire.verb()), int(wire.slot()), wire.available(), wire.why().text(), v1::Verb_Name(wire.verb())};
    row.attackName = wire.attack().name();
    row.description = wire.information().description();
    for (const auto& fact : wire.information().details()) row.details.emplace_back(fact.label(), fact.value());
    const auto answer = [](const auto& e) { return EffectAnswer{e.id(), e.reason(), e.benefit(), int(e.state())}; };
    const auto effect = [&](const v1::EffectRow& e) {
        return ActionEffect{answer(e), e.ref(), e.name(), e.description(), e.source_id(), int(e.participation())};
    };
    for (const auto& e : wire.effects()) row.effects.push_back(effect(e));
    for (const auto& c : wire.candidates())
    {
        TargetOffer target{c.member(), c.why().text(), c.available()};
        for (const auto& e : c.effects()) target.answers.push_back(answer(e));
        for (const auto& e : c.held_effects()) target.held.push_back(effect(e));
        row.targets.push_back(std::move(target));
    }
    for (const auto& option : wire.speak_options())
        if (option.has_member_id() && !option.member_id().empty() && !option.option_id().empty())
            row.lines.push_back({option.member_id(), option.option_id(), option.line(), option.revision(), option.available() && !option.pending(), option.pending()});
    return row;
}
void ReadMember(const v1::PublicMemberInfo& wire, Member& out)
{
    out.id = wire.id();
    out.kind = ReadKind(wire.kind());
    out.name = wire.name();
    out.monster_ref = wire.monster_ref();
    out.class_ref = wire.class_ref();
    out.faction = wire.faction();
    out.appearance_ref = wire.appearance_ref();
}
void ReadSighting(const v1::Sighting& wire, Sighting& out)
{
    out.id = wire.subject();
    out.name = wire.name();
    out.kind = ReadKind(wire.kind());
    out.stance = wire.stance();
    const auto& via = wire.current_via();
    out.current_sight = std::find(via.begin(), via.end(), "sight") != via.end();
    out.has_position = wire.seen().has_position();
    out.cell = Cell(static_cast<int>(wire.seen().position().x()), static_cast<int>(wire.seen().position().y()));
    out.standing = static_cast<int>(wire.seen().standing());
}

namespace v2 = dnd5e::api::session::v1alpha2;
namespace
{
StoryCheck ReadCheck(const v2::Roll& roll, const std::string& label)
{
    StoryCheck check;
    check.label = label; check.expression = roll.expression(); check.total = roll.total(); check.of = roll.of();
    if (roll.has_against()) check.against = roll.against();
    if (roll.has_beaten()) check.beaten = roll.beaten();
    check.faces.assign(roll.dice().begin(), roll.dice().end());
    for (const auto& mod : roll.modifiers()) check.modifiers.emplace_back(mod.source(), mod.value());
    return check;
}
std::string RollLine(const v2::Roll& roll, const std::string& label, const char* against, const char* verdict = "")
{
    if (roll.of() > 0) return "d" + std::to_string(roll.of()) + ": " + std::to_string(roll.total());
    std::string line = (label.empty() ? "" : label + " ") + std::to_string(roll.total());
    if (roll.has_against()) line += std::string(" vs ") + against + " " + std::to_string(roll.against());
    if (*verdict) line += std::string(" — ") + verdict;
    else if (roll.has_beaten()) line += roll.beaten() ? " — beaten" : " — not beaten";
    return line;
}

std::string RosterName(const std::vector<Member>& roster, const std::string& id)
{
    if (id.empty()) return {};
    const auto found = std::find_if(roster.begin(), roster.end(), [&id](const Member& m) { return m.id == id; });
    return found == roster.end() ? std::string{} : found->name;
}
}

void ReadAct(const v2::Act& wire, Act& out, const std::vector<Member>& roster)
{
    out = {};
    out.id = wire.id();
    out.at = wire.at();
    out.act = wire.act();
    out.verb = wire.verb();
    out.family = static_cast<int>(wire.family());
    out.refused = wire.refused();
    out.refusal = wire.refusal();
    out.kind = static_cast<int>(wire.body_case());
    switch (wire.body_case())
    {
        case v2::Act::kPerception:
        {
            const auto& p = wire.perception();
            const bool learned = p.sense() == v2::SENSE_CELLS && p.has_cells();
            const bool revealed = p.sense() == v2::SENSE_REVEAL && p.has_revealed();
            if (!learned && !revealed) break;
            auto& floor = out.floor.emplace();
            floor.observer = p.observer().id();
            for (const auto& source : wire.perceived().via()) floor.via.push_back(source.id());
            auto add = [&floor](const auto& positions) {
                for (const auto& cell : positions) floor.cells.emplace_back(static_cast<int>(cell.x()), static_cast<int>(cell.y()));
            };
            if (learned)
            {
                for (const auto& region : p.cells().regions()) add(region.cells());
                add(p.cells().scenery());
            }
            else add(p.revealed().cells());
            break;
        }
        case v2::Act::kWalk:
            out.display = Act::Kind::Walk;
            out.subject = wire.walk().mover().id();
            break;
        case v2::Act::kAttack:
        {
            out.display = Act::Kind::Attack;
            const auto& attack = wire.attack();
            out.subject = attack.by().id();
            out.target = attack.to().id();
            if (attack.outcome() == v2::ATTACK_OUTCOME_HIT) { out.detail = attack.critical() ? "critical hit" : "hit"; out.damage = attack.damage(); }
            else if (attack.outcome() == v2::ATTACK_OUTCOME_MISS) out.detail = "miss";
            else if (attack.outcome() == v2::ATTACK_OUTCOME_WARDED) out.detail = "warded";
            if (attack.has_roll()) out.check = ReadCheck(attack.roll(), attack.attack().name());
            if (attack.has_roll())
                out.roll_line = RollLine(attack.roll(), attack.attack().name(), "AC",
                    attack.critical() ? "critical hit" : attack.outcome() == v2::ATTACK_OUTCOME_HIT ? "hit" :
                    attack.outcome() == v2::ATTACK_OUTCOME_MISS ? "miss" : "");
            if (attack.has_ward() && attack.ward().has_roll())
                out.roll_line = RollLine(attack.ward().roll(), attack.ward().ability() + " save", "DC");
            break;
        }
        case v2::Act::kSpeech:
        {
            out.display = Act::Kind::Speech;
            const auto& speech = wire.speech();
            out.subject = speech.speaker().id();
            out.target = speech.spoken_to().id();
            out.generic_hearing = !wire.refused() && !speech.has_words() && !speech.has_speaker() &&
                !speech.has_spoken_to() && !speech.has_roll();
            out.member_address = speech.speaker().kind() == v2::PARTY_KIND_MEMBER && speech.spoken_to().kind() == v2::PARTY_KIND_MEMBER;
            out.words = speech.words();
            switch (speech.loudness())
            {
                case v2::LOUDNESS_WHISPER: out.speech_verb = "whispers"; if (!speech.has_words() && out.subject.empty()) out.text = "You hear a voice whispering"; break;
                case v2::LOUDNESS_SHOUT: out.speech_verb = "shouts"; if (!speech.has_words() && out.subject.empty()) out.text = "You hear a voice shouting"; break;
                case v2::LOUDNESS_SCREAM: out.speech_verb = "screams"; if (!speech.has_words() && out.subject.empty()) out.text = "You hear a scream"; break;
                default: out.speech_verb = "says"; if (!speech.has_words() && out.subject.empty()) out.text = "You hear a voice"; break;
            }
            if (speech.has_roll() && !out.subject.empty()) out.check = ReadCheck(speech.roll(), speech.skill());
            if (speech.has_roll()) out.roll_line = out.subject.empty() ? "someone rolled " + std::to_string(speech.roll().total()) : RollLine(speech.roll(), speech.skill(), "DC");
            break;
        }
        case v2::Act::kTableAnswer:
        {
            out.display = Act::Kind::Answer;
            const auto& answer = wire.table_answer();
            out.subject = answer.who().id();
            if (answer.has_dealt())
            {
                out.display = Act::Kind::Temper;
                out.target = out.subject;
                out.subject = answer.dealt().faction().id();
                out.detail = answer.dealt().temper();
                if (answer.dealt().has_roll()) out.roll_line = RollLine(answer.dealt().roll(), "", "DC");
            }
            else
            {
                out.words = answer.word();
                if (!answer.narration().empty())
                {
                    out.display = Act::Kind::Narration;
                    out.words = answer.narration();
                }
                if (answer.has_roll())
                {
                    out.check = ReadCheck(answer.roll(), "");
                    out.roll_line = RollLine(answer.roll(), "", "DC");
                }
            }
            break;
        }
        case v2::Act::kStay:
            out.subject = wire.stay().member().id();
            if (wire.stay().cause() == "encounter:intent:wait" || wire.verb() == "wait" || wire.verb() == "stay")
                out.display = Act::Kind::Stay;
            break;
        case v2::Act::kClock:
            if (wire.clock().mark() == v2::CLOCK_MARK_JOINED)
            {
                out.display = Act::Kind::Join;
                out.subject = wire.clock().member().id();
            }
            else out.subject = wire.clock().turn().member().id();
            break;
        case v2::Act::kCast: out.subject = wire.cast().by().id(); break;
        case v2::Act::kActivate: out.subject = wire.activate().by().id(); break;
        case v2::Act::kDeathSave: out.subject = wire.death_save().by().id(); break;
        case v2::Act::kLoot: out.subject = wire.loot().by().id(); break;
        case v2::Act::kHold:
            out.display = Act::Kind::Hold;
            out.subject = wire.hold().by().id();
            out.words = wire.hold().prop().id();
            break;
        case v2::Act::kDrop: out.subject = wire.drop().by().id(); break;
        case v2::Act::kDoor:
            out.display = Act::Kind::Door;
            out.subject = wire.door().by().id();
            out.words = wire.door().door();
            out.detail = wire.door().state();
            if (wire.door().has_roll()) out.roll_line = RollLine(wire.door().roll(), out.words, "DC");
            break;
        case v2::Act::kEquip: out.subject = wire.equip().by().id(); break;
        case v2::Act::kSneak:
            out.subject = wire.sneak().by().id();
            if (wire.sneak().has_roll()) out.roll_line = RollLine(wire.sneak().roll(), "Stealth", "DC");
            break;
        case v2::Act::kRest: out.subject = wire.rest().by().id(); break;
        case v2::Act::kState:
            out.subject = wire.state().party().id();
            if (wire.state().change() == v2::STATE_KIND_DOWNED) out.display = Act::Kind::Fall;
            break;
        case v2::Act::kShow:
        {
            const auto& show = wire.show();
            out.subject = show.member().id();
            out.detail = show.cause();
            switch (show.show())
            {
                case v2::SHOW_KIND_FADE_OUT: out.display = Act::Kind::FadeOut; break;
                case v2::SHOW_KIND_WORDS: out.display = Act::Kind::ScreenWords; out.words = show.words(); break;
                case v2::SHOW_KIND_FADE_IN: out.display = Act::Kind::FadeIn; break;
                default: break;
            }
            break;
        }
        case v2::Act::kRelocate:
        {
            const auto& move = wire.relocate();
            out.display = Act::Kind::Relocate;
            out.subject = move.mover().id();
            out.words = move.words();
            out.detail = move.cause();
            auto& relocation = out.relocation.emplace();
            using End = Relocation::End;
            switch (move.end())
            {
                case v2::RELOCATE_END_BOTH: relocation.end = End::Both; break;
                case v2::RELOCATE_END_LEFT: relocation.end = End::Left; break;
                case v2::RELOCATE_END_ARRIVED: relocation.end = End::Arrived; break;
                default: break;
            }
            if ((relocation.end == End::Left || relocation.end == End::Both) && move.has_from())
                relocation.from.emplace(move.from().x(), move.from().y());
            if ((relocation.end == End::Arrived || relocation.end == End::Both) && move.has_to())
                relocation.to.emplace(move.to().x(), move.to().y());
            break;
        }
        case v2::Act::kBarred: out.subject = wire.barred().mover().id(); break;
        case v2::Act::kInteract: out.subject = wire.interact().actor().id(); break;
        default: break; // the retired speak body no longer carries player speech
    }
    out.subject_name = RosterName(roster, out.subject);
    out.target_name = RosterName(roster, out.target);
}
}

namespace rpgwire
{
Character ReadCharacter(const dnd5e::api::v1alpha1::Character& wire)
{
    namespace pb = dnd5e::api::v1alpha1;
    return {wire.id(), wire.name(), wire.level(), pb::Class_Name(wire.class_()), pb::Race_Name(wire.race())};
}
LobbyMember ReadLobbyMember(const dnd5e::api::lobby::v1alpha1::LobbyMember& wire)
{
    return {wire.player_id(), wire.character_id(), wire.character_name(), wire.is_host(), wire.is_ready(), wire.is_connected()};
}
Dungeon ReadDungeon(const dnd5e::api::lobby::v1alpha1::DungeonSummary& wire)
{
    return {wire.key(), wire.name()};
}
}
