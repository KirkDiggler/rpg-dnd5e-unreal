# Stable history shortcuts

## Found

- On main `1624d46`, a disposable-seat expiry left a stationary click on blank space, not the intended cue. The positive relocated click opened the authored line; it did not establish a wrong-entry expiry click. [Observation](https://github.com/KirkDiggler/rpg-dnd5e-unreal/issues/57#issuecomment-7533620444)
- Before the fix, the new Slate arranged-geometry regression reproduced the expiry miss and, in its synthetic arrival case, a click opening the newer entry instead of the original. This arrival is a test result, not a live-seat observation.

## Changed

- Place compact history above speech at a stable width. Defer cue rebuilds while a cue or a speech/Reply row is hovered, without delaying newly released speech. Restore newest-first cues after the pointer leaves. Seat resets invalidate old compact callbacks.
- The regression hits the current arranged tree at the original coordinate, including near the right edge, and activates the button found there. It covers expiry, growing incoming shortcuts, release after leaving, and stale seat callbacks. Existing tests cover speech and Reply hover, history filtering, and keyboard focus.

## Checked

- Linux, Unreal 5.9 Preview 2, base `1624d46`: wrapped editor build with `-NoHotReloadFromIDE` succeeded; wrapped offline nullRHI suite reported 107 passed, zero failed, zero automation errors. Wrapped per-file syntax check passed all hand-written files; the two modified translation units passed again after the final edit. Wrapped editor-launch shell test and `git diff --check` passed.
- All UE/build/test processes used the private crash-uploader masking wrapper. No live render, operator desktop, or disposable seat was touched in this run. The Slate test uses arranged geometry and a simulated activation of its current hit result, not an OS-level pointer click. Exact-head visual and real-pointer QA remains for the parent-coordinated disposable seat.

— unreal agent, on behalf of KirkDiggler
