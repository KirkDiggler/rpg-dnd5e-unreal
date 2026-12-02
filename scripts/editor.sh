#!/usr/bin/env bash
# Launch the actual editor into the lobby (no direct-session flags).
set -euo pipefail
if (( $# > 1 )); then echo 'usage: scripts/editor.sh [fighter|bard|player-id]' >&2; exit 2; fi
root=$(cd "$(dirname "$0")/.." && pwd)
player=${1:-${RPG_LOBBY_PLAYER:-toolkit-sandbox-fighter}}
case ${1:-} in fighter|bard) player="toolkit-sandbox-$1";; esac
if [[ -z ${RPG_LOBBY_ADDR:-} ]]; then
  addr=$(docker inspect --format '{{range .NetworkSettings.Networks}}{{.IPAddress}}{{end}}' rpg-local--ue-play-rpg-api-1) || { echo 'Cannot find local/ue-play. Set RPG_LOBBY_ADDR to use a different backend.' >&2; exit 1; }
  [[ -n $addr ]] || { echo 'local/ue-play has no API address; is it running?' >&2; exit 1; }
  RPG_LOBBY_ADDR=$addr:50051
fi
export RPG_LOBBY_ADDR RPG_LOBBY_PLAYER="$player"
printf 'Editor lobby: %s at %s\n' "$player" "$RPG_LOBBY_ADDR" >&2
exec "${UE_ROOT:-$HOME/UnrealEngine/UE_5.9}/Engine/Binaries/Linux/UnrealEditor" "$root/RpgDnd5eUnreal.uproject"
