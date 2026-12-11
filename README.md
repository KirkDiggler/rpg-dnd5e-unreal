# rpg-dnd5e-unreal

The Unreal client of the RPG engine. A second client beside
[rpg-dnd5e-web](https://github.com/KirkDiggler/rpg-dnd5e-web), shaped like
the first: generated code from the same protos, the same auth boundary,
the same seat gates, the same verbs in and record out. It opens no door of
its own, and the engine gains nothing for its sake.

The design is law in `rpg-project`,
[ideas/unreal-client/design.md](https://github.com/KirkDiggler/rpg-project/blob/main/ideas/unreal-client/design.md),
with its rulings; the story that carries the work is
[rpg-project#1237](https://github.com/KirkDiggler/rpg-project/issues/1237):
one engine, every client; generated, never written; intent in, record out;
the same door; no side channel.

## State

Built from [the spike](https://github.com/KirkDiggler/rpg-project/pull/1155),
which proves the concept on Linux with Unreal 5.9: a real game started
from Unreal as a real player on the real stack, a click on the floor
walks, a click on a figure swings, the world answers, and every figure
moves only as the record says.

The game mode joins an existing session. It uses native figures when their
references resolve in the mounted store, and stand-in shapes otherwise.
The opening atlas draws the floor this character already knows. New floor
comes from the character’s own story observations, not later atlas snapshots.
The board matches each observation’s ordering key to a completed player step:
if the story arrives first it waits; if the step has landed it can draw now.
Seeing a friend’s discovery through sharing does not enlarge the character’s map.

A lost figure leaves a translucent shadow at the position the seat observed,
not at the end of its unseen patrol. Seeing it elsewhere replaces the shadow;
seeing its old spot empty removes the shadow without placing a live figure.
During a walk those changes follow the seated figure’s landings, not a timer.
`GetView` is a current read: if the record has advanced beyond the client’s
cursor, the client catches up and reads again. It does not reconstruct missed
intermediate positions from the raw record.

For this seat’s own attack, a single roll presentation holds the target’s
observed fall and the new history rows from click until the die settles. Its
card shows the server’s kept face and total; the cue and reader use the seat
story, where the attack and a separately disclosed fall share a cause. A hit
does not imply a fall. Late sightings remain late, and rejoining a seat does
not replay old attacks as new rolls. This does not synchronize witnesses’ dice.

| Input | Action |
| --- | --- |
| Left click | Walk to a known cell or swing at a seen figure |
| Right drag / WASD | Pan |
| Middle drag | Orbit and tilt (−80° to −20°) |
| Hold Q / E | Rotate left / right without changing tilt |
| Wheel | Step between the four camera levels |
| F | Toggle following the player figure |
| I | Pin the focused weapon offer and target without attacking |
| Esc | Close pinned details first; otherwise cancel a selection, or leave if none is armed |

| Level | Distance | Pitch | Horizontal FOV |
| --- | ---: | ---: | ---: |
| A | 760 cm | −35° | 50° |
| B (default) | 3,300 cm | −60° | 42° |
| C | 4,500 cm | −65° | 42° |
| D | 7,500 cm | −72° | 42° |

The bottom bar shows the clock, who acts, and figure standing on the left,
verbs in the centre, and the commit button on the right. Choose a weapon
(e.g. **Longsword**) to inspect targets. Point at a figure or its name: the
gold ring and preview follow the same person. The card shows base facts,
your effects and disclosed target effects. An out-of-reach target can still
be inspected. To compare two targets, hover the first and press **I**, or use
**Pin** beside its name. The left reader follows that offer, not the pointer;
hover another figure to see its compact preview on the right. If the pinned
offer disappears, the reader says so instead of keeping old damage or effects.
**Esc** closes pinned details before canceling targeting. Reading never swings;
click an available target to attack. Right click cancels targeting. The commit slot is **Wait**
in free roam and **End Turn** in a fight. Neither is bound to a key.

Choose **Say** to ring the visible figures this seat can speak to in cyan.
Hover or keyboard-focus a name to turn its figure’s ring thick and gold —
even if two rows both read **Guard**. Click a row or a ringed figure to see
that person's lines. The gold ring stays while you choose. Only choosing an
available line sends **Speak**; Esc cancels. In the castle, try the Commoner.

Speech appears above **Just happened** in the order the seat receives it. Hover a line to keep reading; move off to resume its eight seconds of reading time. Click it to open that exact entry in history. Reading does not pause play or send a reply. If the speaker addressed you and still offers an enabled line, **Reply** opens that speaker’s current Say menu. Only choosing a line sends it.

**Just happened ›** shows up to three recent outcomes;
background patrol moves and unrelated table picks do not displace a reply.
Select a cue to open **What happened** at that entry. Read the exchange in
order; expand **Breakdown** on the check itself. Earlier rows stay in history
when their cues expire. The reader initially hides routine waits and generic
hearing notices; **Show all events** restores them in place among this seat’s
player-facing history. Esc closes the reader without leaving the seat.

To choose a different dungeon with a seated character, choose **PLAY** on the character screen. For a verified solo host, **Abandon run…** appears next to **REJOIN**. **Keep run** cancels; confirming **Abandon run** ends the encounter and returns to Create/Join with the same character. It does not start another run.

**Restart run…** is available on a verified solo host seat for an authored dungeon,
including a seat opened directly. **Keep playing** or Esc cancels. **Abandon and
restart** ends that run for real, then opens the same dungeon with the same
character in this process. History and map knowledge come from the new run. If
replacement fails after abandonment, **Continue restart** retries the unfinished
step. This is not rejoin, and is not offered for a multiplayer party.

Speech and history use plain Slate controls whether or not private art is mounted.
The panel position and how many lines are on screen are presentation choices,
not requirements of the speech stream. In development builds
only, `rpg.hud.record 1` offers a separate Debug view for raw record beats
and refusals. The player reader never draws from Debug.

**Playback inspector (development only).** Open the Unreal console and enter
`rpg.play.inspector 1`, even *after* rounding a corner or swinging. Look for
`Floor #…` rows: the number of hexes this seat received, the walk and landing
cell they waited for, then how many the board actually added. Two waits mean
different things:

- `waiting for record`: the seat received the hexes, but the client hasn't read
  far enough in the ordered record to match them to a step. `record available`
  means it has; neither message says the figure has landed.
- `waiting · walk … / landing …`: the step is known. The board waits for the
  figure to reach that hex. If the step has `already landed`, it needn't wait.

At startup there may be `no pending step`. If the opening atlas already
contains every hex in the batch, `already known; no draw` means the board
had nothing to add. Receiving five hexes does not mean drawing five new ones.
A separate `Footfall N · member · boundary B · (q,r)` row names each completed
focused walk, even when no floor arrives. `N` counts these diagnostics for this
seat; `B` is the board's local boundary ID, which can skip because relocations
also use boundaries. A late floor batch cannot create another footfall.

`Roll N` identifies one local die: a story
entry can be held for it, or reach history on receipt with no die to wait for.
`history +N` counts the ordered entries released, not damage. A hidden/skipped
die never reports a visible settle. These rows describe game-thread release,
not measured pixels. The inspector retains 32 transitions for this seat;
`2` and higher page back eight at a time, `0` hides it. It sends no verb,
reveals nothing in player history and cannot pause or advance playback.

### Add a landing consumer

On the game thread, attach to the board's `OnFocusWalkLanded()` multicast and
retain its `FDelegateHandle`. The `FRpgWalkLanding` supplies `Member`, local
`Boundary` and landed `Cell`; it is a presentation fact, not a Story event
or a history row. For example, a seat-owned UObject consumer can register a
weak callback (replace `Consume` with the placeholder's own work):

```cpp
TWeakObjectPtr<UMyConsumer> Weak(this);
Handle = Board->OnFocusWalkLanded().AddLambda([Weak](const FRpgWalkLanding& Landing) {
    if (auto* Consumer = Weak.Get()) Consumer->Consume(Landing);
});
// On seat retirement or consumer teardown, while Board is still valid:
Board->OnFocusWalkLanded().Remove(Handle);
Handle.Reset();
```

Do not keep the board or consumer alive just for this callback. `Clear()` also
removes board subscriptions; a new seat must attach again. Callbacks run after
the motion iteration, so they may change motion without invalidating it. The
floor renderer keeps its existing boundary correlation and late-batch behavior;
it need not subscribe. The die-settle path also reports presentation completion,
but has its own ticket and history-release semantics, not a shared mechanism.

## How the project is put together

An Unreal project is a **project** that lists **modules**, each a compiled
unit with its own dependencies, grouped where it helps into **plugins**. No
makefile: the engine's build tool reads a descriptor for each and writes
the build. For this repository they read:

```
RpgDnd5eUnreal.uproject            the project. Its name is the project's,
                                   every target's and the module's
Config/
  DefaultEngine.ini                which map opens, which Game Mode runs it
Source/
  RpgDnd5eUnreal.Target.cs         build the game: which modules, how
  RpgDnd5eUnrealEditor.Target.cs   build the editor's version of the same
  RpgDnd5eUnreal/
    RpgDnd5eUnreal.Build.cs        the game module's dependencies
    RpgDnd5eUnreal.h, .cpp         module entry point and console injections
    RpgGameMode.h, .cpp            opens the board for the command-line target
Plugins/RpgWire/
  RpgWire.uplugin                  the plugin: its modules, and when each loads
  Source/
    RpgWire/
      RpgWire.Build.cs             the core's dependencies, the libraries among them
      Public/                      the headers another module may include:
                                   RpgSession.h, RpgRecordStream.h
      Private/
        pb/                        the compiled contract, generated; 144 files
        RpgSession.cpp             sign in, start a game, send a verb
        RpgRecordStream.cpp        follow the record, live
        Tests/
    RpgClient/
      Public/RpgMotion.h           beat interpretation and hex coordinates
      Private/RpgMotion.cpp        what a record beat means for figures
      Private/Tests/
    RpgBoard/
      RpgBoard.Build.cs            the board's dependencies
      Public/RpgLook.h             look constants and pure colour/box functions
      Public/, Private/            board, HUD, play loop and player controller
    ThirdParty/                    gRPC and protobuf, built by scripts/build-libs.sh; never committed
scripts/                           everything fetched or built goes through these
protos.ref                         the protos tag this client builds against
```

The game module is thin on purpose. The code is in the plugin, in three
modules:

| the module | owns | keeps |
|---|---|---|
| `RpgWire` | talking to the engine: a session, its verbs, the record as it arrives | plain C++; no Unreal type in `Public/` beyond the export macro; every call blocking, off the game thread |
| `RpgClient` | what a beat means: which cells a walk takes, where a swing lands | functions with no world in them, tested against beats the engine wrote |
| `RpgBoard` | showing the board, figures and status; passing play input to the wire | no core type in `Public/`; only record beats move figures |

Three Unreal rules give the tree its shape:

- **`Public/` is what other modules may include.** `Private/` is the
  module's own. `RpgSession.h` is public because the board module calls it.
- **Generated protobuf code cannot cross a module boundary.** Every Unreal
  module is its own shared library, and protobuf's generated symbols break
  across one. So `Private/pb/` compiles as part of `RpgWire`, not in a
  module of its own.
- **A `.Build.cs` is a module's dependency list.** It is C# the build tool
  runs; `RpgWire.Build.cs` is where the gRPC libraries get linked.

At run time, the game mode hosts the board's play loop. The loop sends verbs
through `RpgSession` and takes beats from `RpgRecordStream`; it gives each
beat to `RpgClient` for interpretation before the board shows its motion.

### Adding a control: the Say example

`RpgBoard/Private/RpgSayAdapter.{h,cpp}` is a concrete input-side example,
not a registry or a base class. `Project` turns the current seat offer,
drawn member IDs and labels, and the local selection into the existing panel
button, target rows, line choices and Reply eligibility. `Choose` rechecks the
current offer and displayed members before returning the offered speech value;
a pending, stale or withdrawn choice is not an intent. It needs no world,
widget, transport or running session. The fixture in
`Private/Tests/RpgSayAdapterTest.cpp` exercises that policy directly.

For a future `<action>`, first identify its actual offered fields and needed
local context. Implement and test a small `<Action>Adapter` against those
values, including changed offers and invalid selections; do not invent choices
or rules. Then wire the actual input in `URpgPlay`: supply current scene
identities, project into the appropriate `FRpgPanelModel` contracts, keep
browse/cancel local, revalidate on commit, and let Play's existing lifecycle
and transport dispatch the resulting intent. Extend `RpgHud.cpp` only if the
existing model cannot render the approved control, and add Play/HUD integration
tests proving local browsing sends nothing and a valid commit sends once.
Run the offline suite and per-file gate listed below. Attack, Move and Wait
still use their existing Play wiring; this example does not migrate them or
make action inputs part of playback.

## Where the contract comes from

One merge to the protos repository makes one tag, and every client takes
the contract from that tag:

```mermaid
flowchart LR
    M[".proto on main"] -->|"merge: CI generates,<br/>tags vX.Y.Z"| T["generated branch, tag vX.Y.Z"]
    T -->|"module proxy, the tag's commit"| A["rpg-api (Go)"]
    T -->|"npm tarball of the tag,<br/>from GitHub"| W["rpg-dnd5e-web (TypeScript)"]
    T -->|"git fetch of the tag,<br/>one commit deep"| U["this client"]
    U -->|"buf build, then protoc and grpc_cpp_plugin<br/>built here from the same pin"| P["Plugins/RpgWire/Source/RpgWire/Private/pb/"]
```

The other two clients consume code the protos pipeline generates. This one
consumes the tag's *sources* and generates the C++ itself, with `protoc` and
`grpc_cpp_plugin` that `scripts/build-libs.sh` builds from the same commit as
the runtime (design rulings R3 and R8). Generated C++ is bound to the
protobuf and gRPC it links, so the generators and the runtime come from one
pin and cannot drift. A bump of the contract is a one-line change to
`protos.ref`, as the web's is to its `package.json`; a bump of the runtime
and its generators is a one-line change to `scripts/libs/vcpkg.pin`.

`Private/pb/` is never committed and never edited: a field with the wrong
name is fixed in the protos and regenerated.

The libraries in `Source/ThirdParty/` are built, not fetched.
`scripts/build-libs.sh` takes vcpkg at the commit in
`scripts/libs/vcpkg.pin` and builds gRPC, protobuf, abseil, re2, c-ares,
OpenSSL and zlib with the engine's own compiler against the engine's own
libc++, with the flags a module compiles with — no exceptions, no RTTI,
hidden visibility — through `scripts/libs/ue-linux.toolchain.cmake` and the
triplet beside it. `scripts/test-libs.sh` measures the result: no RTTI, no
exceptions, the pin written down.

## Build and test

Needs Linux, Unreal Engine 5.9, [`buf`](https://buf.build) and a C++
compiler for this machine, which builds the generators. No checkout of the
protos repository is needed.

```
scripts/bootstrap.sh     build the libraries (about ten minutes cold), generate
                         the contract, mount content if rpg-game-assets is
                         beside this repository
scripts/build-libs.sh    build gRPC and protobuf with the engine's own toolchain,
                         from the pin in scripts/libs/vcpkg.pin
scripts/test-libs.sh     the checks on the libraries: built by this
                         repository, built as the module is built, the pin written down
scripts/build.sh         build the editor target
scripts/test.sh          run the tests: beat-reading and board always; the verbs
                         against the engine's test server when RPGWIRE_TEST_ADDR
                         and RPGWIRE_TEST_INFO are set
scripts/perfile-check.py compile every hand-written .cpp on its own
scripts/editor.sh [player] open Unreal Editor; Play enters this player's lobby
scripts/play.sh <scenario> run lobby, tomb, range, walk or castle using UE_SPIKE_INFO
```

`UE_ROOT` says where the engine is, if not `~/UnrealEngine/UE_5.9`. To
work against a branch of the contract before it is published, set
`RPG_API_PROTOS_DIR` to a checkout of it: what is committed at its `HEAD`
is used, never a working tree.

Scenario logs name `COLOUR`, `WALLS`, `GROUND`, `FLOOR`, `VIEW`, `FACTIONS` and `SHOT` as observable facts.

The engine's test server is pinned to rpg-api commit `1ec36d969537113ffe0b8365b19d6b49f83cff15`, which
serves Session, Record, Story, Lobby, and Character on the fixture listener. From the rpg-api
checkout, start a fresh fixture before each scenario pass:

```sh
git fetch origin dev
git worktree add --detach .worktrees/s8-server 1ec36d969537113ffe0b8365b19d6b49f83cff15
cd .worktrees/s8-server
UE_SPIKE_ADDR=127.0.0.1:50151 UE_SPIKE_INFO="$HOME/UnrealEngine/.ue-spike-info.json" \
  go test ./internal/integration/session/ -run '^TestUESpikeServe$' -v -count=1 -timeout 3h
```

Wait for `UE SPIKE READY`, then use `scripts/play.sh` from the client.
For server-backed automation, set `RPGWIRE_TEST_ADDR=127.0.0.1:50151`
and `RPGWIRE_TEST_INFO="$HOME/UnrealEngine/.ue-spike-info.json"`.
Stop the running fixture with `fuser -k 50151/tcp` before restarting it.

## The lobby

Start without seat switches to open **Character select**. Choose a character
and press **PLAY**, or open **CREATE** to make a draft. The form sends only the
supported draft updates and prints any engine refusal as returned. When the
engine reports that the selected character already has a seat, choose **REJOIN**
to return to that session.

On **Lobby entry**, create a room or paste the host's code and press **JOIN**.
On **Party**, the host can **Copy** the join code and select a dungeon. The
member rows show host, readiness, and presence from the server. Both players
choose **READY UP**; only the host can **START**, with everyone ready. After
start the server has seated each character in the encounter; the client opens
the same board and panel the developer path opens.

```sh
# Run in two terminals against the same fresh fixture.
RPG_LOBBY_PLAYER=player-alice scripts/play.sh lobby --play
RPG_LOBBY_PLAYER=player-bob   scripts/play.sh lobby --play
```

For **Play In Editor**, run `./scripts/editor.sh` (seeded fighter), `./scripts/editor.sh bard`, or `./scripts/editor.sh <player-id>`. With no argument, an exported `RPG_LOBBY_PLAYER` takes precedence over the default fighter. The editor launcher finds the running `local/ue-play` API unless `RPG_LOBBY_ADDR` is set. It does not join or restart a run for you.

For `play.sh`, `UE_SPIKE_INFO` supplies the fixture address to the script. `RPG_LOBBY_PLAYER`
selects the Dev identity; the default is `player-alice`. The four older
scenarios still take `-RpgAddr`, `-RpgSession`, `-RpgMember`, and `-RpgPlayer`
as the developer path; those switches bypass the lobby.

## Rules this repository keeps

- **No licensed content.** Nothing from Synty, no GLB or FBX, no engine
  content. Licensed models live in `rpg-game-assets`, the private store,
  and are mounted by `scripts/mount-content.sh`.
- **Nothing generated is edited.** The contract is generated from the
  protos at the tag in `protos.ref`; the libraries are fetched, pinned by
  hash.
- Work in a worktree; attribute as your team; the paper trail is issues
  and pull requests.

Start in [CLAUDE.md](CLAUDE.md).
