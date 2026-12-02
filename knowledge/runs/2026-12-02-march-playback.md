# Run record — authored march playback

## Built

- The client reads private screen cues and disclosed relocation endpoints, then presents live fades, authored words and direct relocation in seat-story order. Catch-up stays in history rather than replaying a live presentation. [Unreal #43](https://github.com/KirkDiggler/rpg-dnd5e-unreal/issues/43)

## Decided

- A relocation is not a path: use only disclosed endpoints and the named member, without animating intervening cells or inferring a destination. Treat screen words as presentation, not guard speech. The authored five rounds describe engine time, not a fixed client animation duration. [Fixture receipt](https://github.com/KirkDiggler/rpg-dnd5e-unreal/issues/43)
- Keep the existing proto pin `v0.1.296`; its generated contract already carries the show and relocation fields. Catch-up acts remain readable in history but do not replay as live effects.

## Found

- On the earlier disposable solo fixture the offered line produced fade out, “The guards march you to the cells.”, relocation with both endpoints from (−3,4) to (−9,10), then fade in. This is the fixture receipt, not a new castle arrest or a post-change rendered verdict. [Unreal #43](https://github.com/KirkDiggler/rpg-dnd5e-unreal/issues/43)
- On KirkDiggler-Kubuntu, Linux, Unreal 5.9, the worker built the editor target with `-NoHotReloadFromIDE` on base commit `75d5ae9` plus this change. After the final source edit, the offline `env -u RPGWIRE_TEST_ADDR -u RPGWIRE_TEST_INFO scripts/test.sh` reported 98 passed and 0 failed; then `scripts/perfile-check.py` reported every hand-written file compiles alone. The server-backed verbs were not run. The editor also logged a ProjectID config import error during a focused run; the automation result itself had zero failures and automation errors.

## Rejoin investigation

- A fresh disposable solo fixture's live render was reported to show fade, authored words and arrival. Authenticated read-only checks on that same confirmed seat returned GetWhere (−9,10) after the march and again at rejoin; its zero-verb rejoin rendered the old hall. No fixture credentials or frames belong in this record.
- The retained record for that seat has joined_at (−3,4), then relocation to (−9,10), and no own moved beat. The rejoin log shows the player figure spawned as soon as joined_at was delivered, before the later relocated beats. `PlanMotion` updates its cell ledger for joined_at and moved, not relocated; retained story acts are deliberately excluded from live presentation. TryReady places the figure from that ledger, not GetWhere. The camera normally follows the focused figure, so this is not explained by camera position alone.
- A controlled Unreal automation reproduction fed that opening sequence through the actual play/board path, then a catch-up relocation. Its actor-position check confirmed the figure remained at (−3,4); the expected current-Where (−9,10) assertion failed. This reproduces the defect in the board actor, but the earlier live render did not log actor coordinates, so its precise actor position was not independently instrumented. The intentionally failing regression patch and logs are kept privately, not committed as a green test.
- After removing that temporary test, the editor target built on KirkDiggler-Kubuntu, Linux, Unreal 5.9 with `-NoHotReloadFromIDE`; offline `scripts/test.sh` reported 98 passed, 0 failed, 0 automation errors and `scripts/perfile-check.py` passed. Server-backed verbs were not run. The ProjectID config import error remained in the editor log.
- A safe bootstrap correction is not yet established. GetWhere is a latest-state read, while the whole-record stream begins at retained history and the seat-story stream independently catches up. Applying a stale Where can undo a newer move; suppressing catch-up relocation without a matching cut can lose a concurrent relocation. The contract does not expose an atomic Where plus record/story cursor, but this is not a finding that the API is defective or a client-side solution impossible.
- A promising alternative is folding the authenticated seat's own story in ID order: the contract supplies WalkAct path cells, a mover's own BOTH RelocateAct endpoints, ordered complete same-ID runs, paged catch-up and stream continuation. The same-seat story read disclosed the own relocation and its endpoints with no refused acts; this fixture had no own walk, and the UE reader currently drops WalkAct.path. The record is session-wide, not seat-perceived: never use it as authority to place other members. A join implementation still needs proof of a baseline when no position-bearing act survives, handling retention/refusals and missing endpoints, and a handoff that cannot apply late catch-up after newer presentation. QueueFloor waits for the record to reach an act ID; that one-way comparison alone does not prove story is complete through a record cursor. No new renderer or gameplay verb was run during this investigation.

## Remaining

- Evaluate the own-seat ordered story fold and its initial baseline and catch-up/live handoff before adding a latest-state read; preserve live story ordering and suppress old one-shot shows. Turn the private red actor-position reproduction into a committed passing regression; cover concurrent movement/relocation, observer identities, withheld endpoints, retention/refusals, and no inferred route. Do not add post-join polling.
- Independently review and visually check moved-seat and observer views for left/arrived/both and withheld endpoints, controls, ordinary speech/history and rejoin catch-up. Compare shipped castle content with its actual effect without claiming a fresh castle arrest. Keep licensed frames and private fixture evidence local.
