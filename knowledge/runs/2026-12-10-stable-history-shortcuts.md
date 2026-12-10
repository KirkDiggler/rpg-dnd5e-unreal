# Stable history shortcuts

## Shipped
- Stable compact shortcuts keep the selected entry under a stationary pointer through speech expiry and protected arrivals; normal newest-first order returns after leaving, and seat reset invalidates old callbacks. Speech timing, reader and engine actions remain unchanged. [PR #59](https://github.com/KirkDiggler/rpg-dnd5e-unreal/pull/59)

## Decided
- Fix the hit target rather than extending the reading timer; protect speech and Reply targets too, and check both expiry and incoming speech. [Issue #57 ruling](https://github.com/KirkDiggler/rpg-dnd5e-unreal/issues/57#issuecomment-7573999762)

## Found
- On main `1624d46`, a real stationary click after expiry hit blank space; moving to the relocated shortcut opened the authored line. This baseline was one expiry miss, not a wrong-entry click or arrival observation. [Issue #57 baseline](https://github.com/KirkDiggler/rpg-dnd5e-unreal/issues/57#issuecomment-7533620444)
- On `e6ff0e8`, real-pointer QA in one seat passed expiry and a bounded offered-line arrival: the same-coordinate click selected the original hail after arrival, but was not timed to establish that speech remained visible at the click. The operator separately reported the build “worked pretty good,” an overall impression rather than confirmation of every case. [QA and limitations](https://github.com/KirkDiggler/rpg-dnd5e-unreal/issues/57#issuecomment-7574446785); [operator impression](https://github.com/KirkDiggler/rpg-dnd5e-unreal/issues/57#issuecomment-7574597052)
- Automated arranged-geometry tests exercise synthetic activations, expiry, arrival, pointer departure and stale seat callbacks; the offline suite and per-file compilation passed on Linux / UE 5.9 Preview 2. These assertions are not OS-level pointer or live-server evidence. [PR #59](https://github.com/KirkDiggler/rpg-dnd5e-unreal/pull/59)

## Mistaken
- The pre-fix synthetic arrival selected the newer entry, but that was a test result, not the live baseline: the real baseline click missed on expiry. [Baseline](https://github.com/KirkDiggler/rpg-dnd5e-unreal/issues/57#issuecomment-7533620444); [PR #59](https://github.com/KirkDiggler/rpg-dnd5e-unreal/pull/59)

— unreal agent, on behalf of KirkDiggler
