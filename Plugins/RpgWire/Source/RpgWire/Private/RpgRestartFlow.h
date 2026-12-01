#pragma once
#include "RpgLobby.h"

namespace rpgwire
{
template<class Transport>
bool EndSoloRun(Transport& host, const std::string& room, const std::string& run,
                const std::string& character, std::string& error)
{
    std::string current, encounter, seat;
    auto read = [&] { return host.Active(current,encounter,error) && host.GetSeat(character,seat,error); };
    if (room.empty() || run.empty() || character.empty() || !read()) return false;
    if (current != room || encounter != run || seat != run) { error = "The active seat changed; select your character again."; return false; }
    if (!host.Solo(room,character,error)) return false;
    std::string ack;
    host.Abandon(room,ack); // A lost acknowledgement is not a reason to abandon twice.
    if (!read()) return false;
    if (current.empty() && encounter.empty() && seat.empty()) return true;
    error = ack.empty() ? "Seat not clear; select your character to refresh." : ack;
    return false;
}

// Runs off the game thread; on failure the caller retains the checkpoint. Each
// retry reads both the lobby and the character seat before deciding what is safe.
template<class Transport>
bool AdvanceRestart(Transport& host, RestartTicket& t, std::string& next, std::string& error)
{
    next.clear(); error.clear();
    auto stop = [&](const char* why) { error = why; return false; };
    std::string room, run, seat;
    if (t.original_lobby.empty() || t.original.empty() || t.dungeon.empty() || t.character.empty())
        return stop("Missing original run details");
    auto refresh = [&] { return host.Active(room,run,error) && host.GetSeat(t.character,seat,error); };
    if (!refresh()) return false;
    if (!t.abandoned)
    {
        if (room == t.original_lobby && run == t.original && seat == run)
        {
            if (!host.Solo(room,t.character,error)) return false;
            t.abandon_sent = true;
            if (!host.Abandon(t.original_lobby,error)) return false;
            t.abandoned = true;
            if (!refresh()) return false;
        }
        else if (t.abandon_sent && room.empty() && seat.empty()) t.abandoned = true;
        else return stop("The active seat changed; no run was abandoned");
    }
    if (t.create_sent && !room.empty() && room == t.replacement_lobby && !run.empty() && run == seat && run != t.original)
    {
        next = run; return true; // Start reply lost, but this exact replacement is seated
    }
    if (!seat.empty() || !run.empty()) return stop("Seat is not clear; no new run started");
    if (t.replacement_lobby.empty())
    {
        if (!room.empty())
        {
            if (!t.create_sent || room == t.original_lobby || !host.Solo(room,t.character,error))
                return stop("A different lobby is active; no new run started");
            // Create has no idempotency key. A waiting lobby may have been made
            // by another client on this account. Do not silently start it.
            if (t.recovery_candidate != room)
            {
                t.recovery_candidate = room;
                error = "Found a waiting solo lobby (" + room + "). Choose Continue restart to start the dungeon there.";
                return false;
            }
            t.replacement_lobby = room;
        }
        else
        {
            t.create_sent = true;
            LobbyRoom created;
            if (!host.CreateLobby(t.character,created,error)) return false;
            if (created.id.empty() || created.id == t.original_lobby) return stop("No replacement lobby returned");
            t.replacement_lobby = room = created.id;
        }
    }
    if (room != t.replacement_lobby) return stop("Replacement lobby is no longer active");
    if (!host.Solo(room,t.character,error) || !host.SetReady(room,true,error) ||
        !host.StartEncounter(room,t.dungeon,next,error)) return false;
    if (next.empty() || next == t.original) return stop("No new encounter returned");
    return true;
}
}
