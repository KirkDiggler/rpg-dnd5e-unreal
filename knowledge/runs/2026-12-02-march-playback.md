# Run record — authored march playback

## Built

- The client reads private screen cues and disclosed relocation endpoints, then presents live fades, authored words and direct relocation in seat-story order. Catch-up stays in history rather than replaying a live presentation. [Unreal #43](https://github.com/KirkDiggler/rpg-dnd5e-unreal/issues/43)

## Decided

- A relocation is not a path: use only disclosed endpoints and the named member, without animating intervening cells or inferring a destination. Treat screen words as presentation, not guard speech. The authored five rounds describe engine time, not a fixed client animation duration. [Fixture receipt](https://github.com/KirkDiggler/rpg-dnd5e-unreal/issues/43)
- Keep the existing proto pin `v0.1.296`; its generated contract already carries the show and relocation fields. Catch-up acts remain readable in history but do not replay as live effects.

## Found

- On the earlier disposable solo fixture the offered line produced fade out, “The guards march you to the cells.”, relocation with both endpoints from (−3,4) to (−9,10), then fade in. This is the fixture receipt, not a new castle arrest or a post-change rendered verdict. [Unreal #43](https://github.com/KirkDiggler/rpg-dnd5e-unreal/issues/43)
- On KirkDiggler-Kubuntu, Linux, Unreal 5.9, the worker built the editor target with `-NoHotReloadFromIDE` on base commit `75d5ae9` plus this change. After the final source edit, the offline `env -u RPGWIRE_TEST_ADDR -u RPGWIRE_TEST_INFO scripts/test.sh` reported 98 passed and 0 failed; then `scripts/perfile-check.py` reported every hand-written file compiles alone. The server-backed verbs were not run. The editor also logged a ProjectID config import error during a focused run; the automation result itself had zero failures and automation errors.

## Remaining

- Not rendered or independently reviewed yet. On a fresh disposable fixture, visually check fade out, exact readable words, direct movement of only the disclosed member and fade in; check moved-seat and observer views for left/arrived/both and withheld endpoints; verify catch-up does not replay, controls remain usable, and ordinary speech/history still works. Compare the shipped castle content with its actual effect without claiming a fresh castle arrest. Keep licensed frames and private fixture evidence local.
