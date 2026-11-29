#!/usr/bin/env bash
# Exercise the board against an already-running engine fixture. The fixture is
# mutable; use a fresh server before a scenario pass.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
UE_ROOT="${UE_ROOT:-$HOME/UnrealEngine/UE_5.9}"
SCENARIO="${1:-}"
MODE="${2:-}"
usage() { echo 'usage: scripts/play.sh <tomb|range|walk|castle|lobby> [--play]' >&2; exit 1; }
[ "$#" -le 2 ] && { [ -z "$MODE" ] || [ "$MODE" = --play ]; } || usage

case "$SCENARIO" in
  tomb)   MEMBER_KEY=fighter; EXIT_AT=12; ACTS='rpg.play.click 2 1 @3,rpg.play.verb end-turn @6' ;;
  range)  MEMBER_KEY=archer;  EXIT_AT=6;  ACTS='rpg.play.click 4 1 @3' ;;
  walk)   MEMBER_KEY=walker;  EXIT_AT=10; ACTS='rpg.play.click 3 1 @3,rpg.play.where ue-walker @8' ;;
  castle) MEMBER_KEY=castle_member; EXIT_AT=53; ACTS='' ;;
  lobby)  ;;
  *) usage ;;
esac

INFO="${UE_SPIKE_INFO:-$HOME/UnrealEngine/.ue-spike-info.json}"
read_key() { jq -er --arg key "$1" '.[$key] | strings | select(length > 0)' "$INFO"; }

# Called by play.sh after the shared env/config parsing.
if [ "$SCENARIO" = lobby ]; then
  ADDR="$(read_key addr)" || { echo "FAIL fixture info ($INFO)"; exit 1; }
  OUT="$ROOT/Saved/PlayShots"
  mkdir -p "$OUT"
  EDITOR=("$UE_ROOT/Engine/Binaries/Linux/UnrealEditor-Cmd" "$ROOT/RpgDnd5eUnreal.uproject"
    /Engine/Maps/Entry -game -NoSound -stdout -FullStdOutLogOutput)
  export RPG_LOBBY_ADDR="$ADDR"
  export RPG_LOBBY_PLAYER="${RPG_LOBBY_PLAYER:-player-alice}"
  export RPG_LOBBY_PLAY_SHOT="$OUT/lobby-play.png"
  if [ "$MODE" = --play ]; then
    export RPG_LOBBY_PLAY_SHOT="$OUT/lobby-play-$RPG_LOBBY_PLAYER.png"
    exec "${EDITOR[@]}" -windowed -ResX=1280 -ResY=720
  fi
  LOG="$OUT/lobby.log"
  rm -f "$OUT"/lobby-{character,entry,party,play}.png
  CMDS="rpg.lobby.shot '$OUT/lobby-character.png' @2,rpg.lobby.create @3"
  CMDS+=",rpg.lobby.create Alice RACE_HUMAN CLASS_FIGHTER BACKGROUND_HERMIT @6"
  CMDS+=",rpg.lobby.choice human-languages 0 LANGUAGE_ORC @6.2"
  CMDS+=",rpg.lobby.choice fighter-skills 0 SKILL_ATHLETICS @6.3,rpg.lobby.choice fighter-skills 1 SKILL_PERCEPTION @6.4"
  CMDS+=",rpg.lobby.choice fighter-fighting-style 0 FIGHTING_STYLE_DEFENSE @6.5,rpg.lobby.choice fighter-armor 0 fighter-armor-a @6.6"
  CMDS+=",rpg.lobby.choice fighter-weapons-primary 0 fighter-weapon-a|WEAPON_LONGSWORD @6.7"
  CMDS+=",rpg.lobby.choice fighter-weapons-secondary 0 fighter-ranged-a @7.0,rpg.lobby.choice fighter-pack 0 fighter-pack-a @7.2"
  CMDS+=",rpg.lobby.finalize @8"
  CMDS+=",rpg.lobby.play @9,rpg.lobby.shot '$OUT/lobby-entry.png' @11,rpg.lobby.create-lobby @12"
  CMDS+=",rpg.lobby.ready @15,rpg.lobby.dungeon the-mad-king @16,rpg.lobby.shot '$OUT/lobby-party.png' @18"
  CMDS+=",rpg.lobby.start @19,rpg.play.exit @25,rpg.lobby.exit @26"
  RESULT=0
  timeout --kill-after=5s 90s "${EDITOR[@]}" -RenderOffscreen -ResX=1280 -ResY=720 -unattended "-ExecCmds=$CMDS" > "$LOG" 2>&1 || RESULT=$?
  FAILS=0
  if awk '
    /LogRpgPlay: Display: / {
      sub(/^.*LogRpgPlay: Display: /, ""); sub(/\r$/, "")
      if ($1 == "LOBBY" && $2 == "start") { encounter=$3; sub(/^encounter=/, "", encounter) }
      if ($1 == "SEAT") { member=$2; seat=$3; sub(/^session=/, "", seat) }
      if ($1 == "PLAY" && $2 ~ /^addr=/) { play=$3; played=$4; sub(/^session=/, "", play) }
      if ($1 == "FIGURE" && "member=" $2 == member && $3 ~ /^native=\/Game\/PolygonFantasyKingdom\//) native=1
      if ($1 == "PIXEL" && $2 ~ /^cell-/) floor=1
    }
    END { exit !(encounter != "" && encounter == seat && seat == play && member == played && native && floor) }
  ' "$LOG" && [ -s "$OUT/lobby-play.png" ]; then echo 'PASS lobby seat'; else echo 'FAIL lobby seat'; FAILS=1; fi
  if awk '
    /LogRpgPlay: Display: / {
      sub(/^.*LogRpgPlay: Display: /, ""); sub(/\r$/, "")
      if ($1 == "PANEL" && $2 == "lobby" && $6 > $4 && $7 > $5) rect=$3
      if ($1 == "SHOT" && rect != "" && $0 ~ ("/lobby-" rect "\\.png$")) shots[rect]=1
      if ($1 == "LOBBY" && $2 == "dungeon" && $3 != "") dungeon=1
      if ($1 == "LOBBY" && $2 == "created" && $4 ~ /^code=.+/) code=1
      if ($1 == "LOBBY" && $2 == "draft" && $3 == "finalized") created=1
    }
    END { exit !(shots["character"] && shots["entry"] && shots["party"] && dungeon && code && created) }
  ' "$LOG" && [ -s "$OUT/lobby-character.png" ] && [ -s "$OUT/lobby-entry.png" ] && [ -s "$OUT/lobby-party.png" ]; then
    echo 'PASS lobby screens'
  else
    echo 'FAIL lobby screens'
    FAILS=1
  fi
  printf 'lobby: editor result=%s; log: %s; frames: %s\n' "$RESULT" "$LOG" "$OUT"
  [ "$RESULT" -eq 0 ] && [ "$FAILS" -eq 0 ]
  exit $?
fi

HOST_KEY="${MEMBER_KEY}_host"
if [ "$SCENARIO" = castle ]; then HOST_KEY=castle_host; fi
if ! ADDR="$(read_key addr)" || ! SESSION="$(read_key "$SCENARIO")" ||
   ! MEMBER="$(read_key "$MEMBER_KEY")" || ! PLAYER="$(read_key "$HOST_KEY")"; then
  echo "FAIL fixture info ($INFO)"
  exit 1
fi

OUT="$ROOT/Saved/PlayShots"
FRAME="$OUT/$SCENARIO.png"
LOG="$OUT/$SCENARIO.log"
mkdir -p "$OUT"
EDITOR=("$UE_ROOT/Engine/Binaries/Linux/UnrealEditor-Cmd" "$ROOT/RpgDnd5eUnreal.uproject"
  /Engine/Maps/Entry -game -NoSound -stdout -FullStdOutLogOutput
  "-RpgAddr=$ADDR" "-RpgSession=$SESSION" "-RpgMember=$MEMBER" "-RpgPlayer=$PLAYER")
WIDTH="${RPG_PLAY_RES_X:-1280}"
HEIGHT="${RPG_PLAY_RES_Y:-720}"
RESULT=0
if [ "$MODE" = --play ]; then
  LOG="$OUT/$SCENARIO-play.log"
  PLAYFRAME="$OUT/$SCENARIO-play.png"
  if [ -e "$PLAYFRAME" ]; then unlink "$PLAYFRAME"; fi
  "${EDITOR[@]}" -windowed "-ResX=$WIDTH" "-ResY=$HEIGHT" "-RpgShotOnJoin=$PLAYFRAME" > "$LOG" 2>&1 || RESULT=$?
else
  # A prior run must not stand in for a frame this run actually produced.
  if [ -e "$FRAME" ]; then unlink "$FRAME"; fi
  if [ "$SCENARIO" = castle ]; then
    for shot in A B C D shadow panel-wait panel bar events-walk events say; do rm -f "$OUT/castle-$shot.png"; done
    ACTS="rpg.cam.level A @1,rpg.play.shot '$OUT/castle-A.png' @3"
    ACTS+=",rpg.cam.level B @4,rpg.play.shot '$OUT/castle-B.png' @6,rpg.play.shot '$FRAME' @7,rpg.play.shot '$OUT/castle-bar.png' ui @7.5"
    ACTS+=",rpg.play.pointer down Say @8,rpg.play.pointer up refresh @8.5,rpg.play.pointer up Say @9,rpg.play.figure pedlar @10,rpg.play.shot '$OUT/castle-say.png' ui @11,rpg.play.option tonight @12,rpg.play.pointer down Help @13,rpg.play.pointer up Help @13.5,rpg.play.pointer down Dodge @15,rpg.play.pointer up Dodge @15.5"
    ACTS+=",rpg.cam.level C @18,rpg.play.shot '$OUT/castle-C.png' @20,rpg.cam.level D @21,rpg.play.shot '$OUT/castle-D.png' @23"
    ACTS+=",rpg.play.key Q @24,rpg.play.key E @25,rpg.play.click -3 16 cell @26,rpg.play.click -4 15 cell @27,rpg.play.click -3 16 cell @28,rpg.play.shot '$OUT/castle-events-walk.png' ui @28.5,rpg.play.click -8 16 cell @29"
    ACTS+=",rpg.play.click -7 14 cell @32,rpg.play.click -7 13 cell @34,rpg.play.click -6 12 cell @35,rpg.play.click -3 9 cell @36,rpg.play.shot '$OUT/castle-shadow.png' @38"
    ACTS+=",rpg.play.shot '$OUT/castle-panel-wait.png' ui @39,rpg.play.verb wait @40,rpg.play.shot '$OUT/castle-events.png' ui @41,rpg.play.click -3 9 cell @43,rpg.play.click gate-2 @45,rpg.play.shot '$OUT/castle-panel.png' ui @47"
  fi
  if [ "$SCENARIO" = castle ]; then COMMANDS="$ACTS,rpg.play.exit @$EXIT_AT";
  else COMMANDS="${ACTS:+$ACTS,}rpg.play.shot '$FRAME' @$((EXIT_AT - 1)),rpg.play.exit @$EXIT_AT"; fi
  timeout --kill-after=5s 90s "${EDITOR[@]}" -RenderOffscreen "-ResX=$WIDTH" "-ResY=$HEIGHT" -unattended "-ExecCmds=$COMMANDS" > "$LOG" 2>&1 || RESULT=$?
fi

FAILS=0
check() {
  local fact="$1"; shift
  if "$@"; then printf 'PASS %s\n' "$fact"; else printf 'FAIL %s\n' "$fact"; FAILS=$((FAILS + 1)); fi
}
logged() { grep -aqF -- "LogRpgPlay: Display: $1" "$LOG"; }
matches() { grep -aqE -- "LogRpgPlay: Display: $1" "$LOG"; }
not_logged() { ! logged "$1"; }
counted() { [ "$(grep -acF -- "LogRpgPlay: Display: $1" "$LOG")" -eq "$2" ]; }
tomb_walls_match_atlas() {
  awk '/LogRpgPlay: Display: ATLAS cells=/ { if (seen) bad=1; if (match($0, /placed=[0-9]+/)) { n=substr($0,RSTART+7,RLENGTH-7)+0; seen=1 } else bad=1 }
       /LogRpgPlay: Display: WALLS drawn=/ && seen { if (match($0, /drawn=[0-9]+/)) { w=substr($0,RSTART+6,RLENGTH-6)+0; if (!((n==0 && w==0) || (n>0 && w>0))) bad=1; pairs++ } else bad=1; seen=0 }
       END { exit (bad || seen || !pairs) }' "$LOG"
}
after_end_turn() {
  awk -v wanted="$1" '/LogRpgPlay: Display: VERB end-turn / { ended=1 } ended && index($0, "LogRpgPlay: Display: " wanted) { found=1 } END { exit !found }' "$LOG"
}
refusal_shown() {
  local words
  words="$(sed -n 's/^.*LogRpgPlay: Display: REFUSED attack \(.*[^[:space:]]\)[[:space:]]*$/\1/p' "$LOG" | head -n 1)"
  [ -n "$words" ] && grep -aF 'LogRpgPlay: Display: STATUS ' "$LOG" | grep -F -- "$words" >/dev/null
}

KINGDOM=/Game/PolygonFantasyKingdom/Meshes/CharactersUE4
MOUNTED=0
if [ -f "$ROOT/Config/RpgGameAssetsManifest.json" ] && [ -d "$ROOT/Content/PolygonFantasyKingdom" ]; then MOUNTED=1; fi
native_or_colour() {
  local name="$1" asset="$2" colour="$3"
  if [ "$MOUNTED" -eq 1 ]; then
    check "$name native" logged "FIGURE $name native=$KINGDOM/$asset"
  else
    check "$name colour" logged "COLOUR $name $colour"
  fi
}
castle_guard_frame() {
  awk -v prefix="$KINGDOM/BP_Chr_Soldier_" '
    /LogRpgPlay: Display: / {
      sub(/^.*LogRpgPlay: Display: /, ""); sub(/\r$/, "")
      if ($1 == "SHOT") exit
      if ($1 == "JOINED" && $2 ~ /^gate-/) guards[$2] = 1
      if ($1 == "LOST") delete guards[$2]
      if ($1 == "FIGURE" && $2 ~ /^gate-/ && index($3, "native=") == 1)
        soldier[$2] = index($3, "native=" prefix) == 1
      if ($1 == "PIXEL" && $7 == "NATIVE") pixel[$2] = 1
    }
    END {
      for (guard in guards) {
        n++
        if (!soldier[guard] || !pixel[guard]) bad = 1
      }
      exit (!n || bad)
    }' "$LOG"
}

if [ "$MODE" = --play ]; then
  # SIGHT lines are emitted only for this observer's parsed gained entries.
  # Correlate all three facts to the same member, not three unrelated lines.
  facts="$(awk -v observer="$MEMBER" '
    /LogRpgPlay: Display: / {
      sub(/^.*LogRpgPlay: Display: /, ""); sub(/\r$/, "")
      if ($1 == "SIGHT" && $2 == "observer=" observer && $3 ~ /^gained=/) {
        sight[substr($3, 8)] = 1
      } else if ($1 == "JOINED" && sight[$2]) {
        joined[$2] = 1; seenJoin = 1
      } else if ($1 == "ROSTER" && $3 ~ /^members=/) {
        n = split(substr($3, 9), roster, ",")
        for (i = 1; i <= n; ++i) resolved[roster[i]] = 1
      } else if ($1 == "FIGURE" && $3 == "side=monster" && resolved[$2] && sight[$2]) {
        monster[$2] = 1; seenMonster = 1
      } else if ($1 == "MOTION" && $2 == "walk" && monster[$3]) {
        seenWalk = 1
      } else if ($1 == "LOST") {
        delete sight[$2]; delete joined[$2]; delete resolved[$2]; delete monster[$2]
      }
    }
    END { print seenJoin+0, seenMonster+0, seenWalk+0 }
  ' "$LOG")"
  read -r JOINED MONSTER WALKED <<< "$facts"
  check frame test -s "$PLAYFRAME"
  check palette python3 "$ROOT/scripts/lookcheck.py" "$PLAYFRAME" "$LOG"
  check 'sighted member joined' test "$JOINED" -eq 1
  check 'admitted member resolved to monster from roster' test "$MONSTER" -eq 1
  check 'admitted monster walked' test "$WALKED" -eq 1
  if [ "$SCENARIO" = castle ] && [ "$MOUNTED" -eq 1 ]; then
    check 'castle guards in this frame resolved to native soldiers' castle_guard_frame
  fi
  if [ "$RESULT" -ne 0 ]; then
    echo "FAIL game process (status $RESULT; log: $LOG)"
    FAILS=$((FAILS + 1))
  fi
  exit "$FAILS"
fi

check 'floor material' matches 'FLOOR cells=[0-9]+ material=VertexColorViewMode_ColorOnly'
check 'no missing object' bash -c '! grep -aq "Failed to find object" "$1"' _ "$LOG"
check 'ground' logged 'GROUND ok'
check "process exited within timeout (status $RESULT)" test "$RESULT" -eq 0
check 'play target' logged "PLAY addr=$ADDR session=$SESSION member=$MEMBER"
case "$SCENARIO" in
  tomb)
    native_or_colour ue-fighter BP_Chr_Rider_01 '#63B3ED'
    check 'dummy uses a stand-in' logged 'FIGURE ue-dummy shape'
    check 'dummy colour' logged 'COLOUR ue-dummy #E53E3E'
    check 'dummy active colour after end turn' after_end_turn 'COLOUR ue-dummy #FC8181'
    if [ "$MOUNTED" -eq 0 ]; then check 'fighter inactive colour after end turn' after_end_turn 'COLOUR ue-fighter #3182CE'; fi
    check 'walls match atlas placement' tomb_walls_match_atlas
    check 'roster names the fighter and skeleton'  matches 'ROSTER n=2 members=(ue-fighter,ue-dummy|ue-dummy,ue-fighter)\r?$'
    check 'turn clock' logged 'AFFORD clock=2 '
    check 'attack sent' logged 'VERB attack ue-fighter ue-dummy'
    check 'attack beat' matches 'BEAT (struck|missed) act='
    check 'fighter is player' logged 'FIGURE ue-fighter side=player'
    check 'dummy is monster' logged 'FIGURE ue-dummy side=monster'
    check 'fighter swing' logged 'MOTION swing ue-fighter'
    check 'end turn sent' logged 'VERB end-turn ue-fighter'
    check 'turn ended beat' logged 'BEAT turn-ended '
    check 'turn marker motion' matches 'MOTION turn [^[:space:]]+'
    ;;
  range)
    native_or_colour ue-archer BP_Chr_Rider_01 '#63B3ED'
    check 'far skeleton uses a stand-in' logged 'FIGURE ue-far shape'
    check 'far colour' logged 'COLOUR ue-far #E53E3E'
    check 'turn clock' logged 'AFFORD clock=2 '
    check 'attack sent' logged 'VERB attack ue-archer ue-far'
    check 'attack refused with words' matches 'REFUSED attack [^[:space:]]'
    check 'refusal shown' refusal_shown
    check 'no swing' not_logged 'MOTION swing'
    ;;
  walk)
    native_or_colour ue-walker BP_Chr_Rider_01 '#63B3ED'
    check 'world clock' logged 'AFFORD clock=1 '
    check 'move sent' logged 'VERB move ue-walker (1,1)…(3,1)'
    check 'two moved beats' counted 'BEAT moved ' 2
    check 'two walk motions' counted 'MOTION walk ue-walker' 2
    check 'walker reached the cell' logged 'CELL ue-walker 3 1'
    check 'no turn ended beat' not_logged 'BEAT turn-ended '
    ;;
  castle)
    native_or_colour alice BP_Chr_Rider_01 '#63B3ED'
    native_or_colour pedlar BP_Chr_Merchant_01 '#E53E3E'
    for level in A B C D; do
      python3 "$ROOT/scripts/lookcheck.py" "$OUT/castle-$level.png" "$LOG" camera "$level" "$MOUNTED" || FAILS=$((FAILS + 1))
    done
    check 'camera rotates both ways' counted 'CAM rotate yaw=' 2
    check 'pedlar lost' logged 'SHADOW pedlar standing='
    python3 "$ROOT/scripts/lookcheck.py" "$OUT/castle-shadow.png" "$LOG" shadow pedlar || FAILS=$((FAILS + 1))
    python3 "$ROOT/scripts/lookcheck.py" "$OUT/castle-bar.png" "$LOG" panel Wait || FAILS=$((FAILS + 1))
    python3 "$ROOT/scripts/lookcheck.py" "$OUT/castle-bar.png" "$LOG" events opening || FAILS=$((FAILS + 1))
    python3 "$ROOT/scripts/lookcheck.py" "$OUT/castle-events-walk.png" "$LOG" events walk || FAILS=$((FAILS + 1))
    python3 "$ROOT/scripts/lookcheck.py" "$OUT/castle-events.png" "$LOG" events after-wait || FAILS=$((FAILS + 1))
    check wait bash -c 'grep -aF "VERB wait alice" "$1" >/dev/null && grep -aF "STAY alice cause=encounter:intent:wait" "$1" >/dev/null' _ "$LOG"
    python3 "$ROOT/scripts/lookcheck.py" "$OUT/castle-panel-wait.png" "$LOG" panel Wait || FAILS=$((FAILS + 1))
    python3 "$ROOT/scripts/lookcheck.py" "$OUT/castle-panel.png" "$LOG" panel 'End Turn' || FAILS=$((FAILS + 1))
    for target in say help activate; do
      check "panel click $target" python3 "$ROOT/scripts/lookcheck.py" pointer "$LOG" "$target"
    done
    check 'panel say' bash -c 'grep -aqF "VERB speak pedlar tonight" "$1" && ! grep -aqF "REFUSED speak " "$1" && python3 "$2" "$3" "$1" panel "What’s all the bustle?" && python3 "$2" "$3" "$1" panel "Oi! Pedlar! What have you got to sell?"' _ "$LOG" "$ROOT/scripts/lookcheck.py" "$OUT/castle-say.png"
    check 'panel activate' python3 "$ROOT/scripts/lookcheck.py" "$OUT/castle-bar.png" "$LOG" activate opening
    if [ "$MOUNTED" -eq 1 ]; then
      check 'hud skin' python3 "$ROOT/scripts/lookcheck.py" "$OUT/castle-bar.png" "$LOG" skin Wait
    else
      check 'hud skin absent' not_logged 'HUD skin '
    fi
    check 'walls drawn' matches 'WALLS drawn=7\r?$'
    check 'nonempty roster' matches 'ROSTER n=[1-9][0-9]* '
    check 'pedlar is monster' logged 'FIGURE pedlar side=monster'
    check 'nonempty atlas' matches 'ATLAS cells=[1-9][0-9]* '
    check 'clock reported' matches 'AFFORD clock=[12] '
    ;;
esac
check 'exit logged' logged 'EXIT'
check 'no refused exit' not_logged 'REFUSED exit'
check frame test -s "$FRAME"
check palette python3 "$ROOT/scripts/lookcheck.py" "$FRAME" "$LOG"
exit "$FAILS"
