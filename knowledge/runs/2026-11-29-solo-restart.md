# Restart a solo run without carrying its map forward

## Shipped

- For playtest: a confirmed solo host can abandon a run and start the same authored dungeon with the same character, from either the normal lobby or a direct seat. [Restart issue](https://github.com/KirkDiggler/rpg-dnd5e-unreal/issues/15)

## Decided

- Verify the actual lobby roster, including disconnected members: an active lobby ID identifies a room but not its host or whether it is solo. [Lobby adapter](../../Plugins/RpgWire/Source/RpgWire/Private/RpgLobby.cpp)
- Keep the original lobby ID separate from the replacement. Reconcile the character seat before retrying; an unacknowledged Create with a waiting solo lobby needs an explicit decision, not a second Create or a blind Start. [Restart sequence](../../Plugins/RpgWire/Source/RpgWire/Private/RpgRestartFlow.h)
- Pass only the destination seat across a fresh local map load: the old actor, HUD, history and geometry are not state to merge. [Seat handoff](../../Source/RpgDnd5eUnreal/RpgNextSeat.h)

## Found

- In `local/ue-play` the disposable seat grew from 128 known cells to 157; its replacement had 128 visible and 128 known with none of the 29 newly learned cells, including (−13,9). Recent cues went from three to zero. This is a run-isolation check, not evidence about reveal timing inside a walk. [Player-contract story](https://github.com/KirkDiggler/rpg-project/issues/1351)

## Mistaken

- The offline automation filter initially omitted the new lobby workflow test. An unchanged baseline count caught it; the filter now includes the lobby tests without enabling the external wire-verb fixtures. [Test runner](../../scripts/test.sh)
