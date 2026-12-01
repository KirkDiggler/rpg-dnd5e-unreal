#!/usr/bin/env bash
# No Docker or Unreal process: capture exactly what the editor would receive.
set -euo pipefail
scripts=$(cd "$(dirname "$0")/.." && pwd)
tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
export UE_ROOT="$tmp/ue" PATH="$tmp:$PATH"
mkdir -p "$UE_ROOT/Engine/Binaries/Linux"
printf '%s\n' '#!/bin/sh' 'printf "%s\n" "$RPG_LOBBY_PLAYER" "$RPG_LOBBY_ADDR" "$@"' > "$UE_ROOT/Engine/Binaries/Linux/UnrealEditor"
printf '%s\n' '#!/bin/sh' 'echo 192.0.2.5' > "$tmp/docker"
chmod +x "$tmp/docker" "$UE_ROOT/Engine/Binaries/Linux/UnrealEditor"
unset RPG_LOBBY_PLAYER RPG_LOBBY_ADDR
check(){ local expected=$1 address=$2 actual; shift 2; actual=$("$scripts/editor.sh" "$@"); [[ $actual == "$expected"$'\n'"$address"$'\n'"$(dirname "$scripts")/RpgDnd5eUnreal.uproject" ]]; }
check toolkit-sandbox-fighter 192.0.2.5:50051
export RPG_LOBBY_PLAYER=test-player RPG_LOBBY_ADDR=localhost:50151
check test-player localhost:50151
check toolkit-sandbox-bard localhost:50151 bard
check another-player localhost:50151 another-player
if "$scripts/editor.sh" fighter extra; then exit 1; fi
printf 'PASS editor launch: default, exported ID/address, alias, explicit ID, argument guard\n'
