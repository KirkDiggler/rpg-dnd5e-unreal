# Run record — an independent landing consumer

## Shipped
- A typed focused-walk landing multicast and a separately attached numbered playback-inspector diagnostic. The floor consumer remains unchanged. [Issue #60](https://github.com/KirkDiggler/rpg-dnd5e-unreal/issues/60); [draft PR #61](https://github.com/KirkDiggler/rpg-dnd5e-unreal/pull/61).

## Decided
- Emit only when a focused walk reaches its presented endpoint, after motion iteration; board clear invalidates pending dispatch and subscriptions. Consumers own their handles and detach on seat teardown. Boundary IDs include relocation cuts and are not footfall counts. Die settle remains a distinct ticketed history-release path. [Trace and direction](https://github.com/KirkDiggler/rpg-project/issues/1378#issuecomment-7597410236)

## Found
- Linux UE 5.9, starting at `70d6238`: wrapped native editor build (`-NoHotReloadFromIDE`) and offline suite passed 109 tests, with no failures or automation errors. The wrapped per-file gate compiled every handwritten C++ file alone. Real-board tests include independent observers without new floor, late floor, relocation, catch-up, cancellation and board clear during a landing callback; the existing corner and die-settle regressions also passed. These are null-RHI automation results, not a rendered-client or operator playtest. No server-backed tests or licensed assets were used. [Issue #60](https://github.com/KirkDiggler/rpg-dnd5e-unreal/issues/60)

## Mistaken
- The first red build only proved that the proposed API did not exist, not that playback behavior was wrong. After adding an inert seam, the offline suite failed the actual landing and inspector assertions (107 passed, one failed); implementing dispatch made those assertions green. A boundary is not a footstep: relocation consumes one without producing a marker. [Issue #60](https://github.com/KirkDiggler/rpg-dnd5e-unreal/issues/60)

— unreal agent, on behalf of KirkDiggler
