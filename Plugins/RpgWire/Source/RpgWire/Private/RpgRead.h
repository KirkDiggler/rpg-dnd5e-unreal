#pragma once
#include "RpgLobby.h"
namespace dnd5e::api::lobby::v1alpha1 { class LobbyMember; class DungeonSummary; }
namespace dnd5e::api::v1alpha1 { class Character; }
namespace dnd5e::api::session::v1alpha1 { class PublicMemberInfo; class Sighting; class Declaration; }
namespace dnd5e::api::session::v1alpha2 { class Act; }
namespace rpgwire
{
Character ReadCharacter(const dnd5e::api::v1alpha1::Character& wire);
LobbyMember ReadLobbyMember(const dnd5e::api::lobby::v1alpha1::LobbyMember& wire);
Dungeon ReadDungeon(const dnd5e::api::lobby::v1alpha1::DungeonSummary& wire);
void ReadAct(const dnd5e::api::session::v1alpha2::Act& wire, Act& out, const std::vector<Member>& roster = {});
Declaration ReadDeclaration(const dnd5e::api::session::v1alpha1::Declaration& wire);
void ReadMember(const dnd5e::api::session::v1alpha1::PublicMemberInfo& wire, Member& out);
void ReadSighting(const dnd5e::api::session::v1alpha1::Sighting& wire, Sighting& out);
}
