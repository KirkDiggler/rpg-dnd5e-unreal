# Run record — Say action adapter

## Shipped
- A directly testable Say offer projection and current-choice-to-intent adapter, wired into Play with existing panel contracts and a next-control walkthrough; other verbs stay put. [Draft PR #63](https://github.com/KirkDiggler/rpg-dnd5e-unreal/pull/63)

## Decided
- Play retains scene identity, lifecycle and dispatch; the adapter receives only the current offer, drawn identities and local selection, because the approved input-side seam does not own transport or playback. [Approved trace](https://github.com/KirkDiggler/rpg-project/issues/1378#issuecomment-7597410236)
- Pending lines cannot commit even when marked enabled; their existing projection is retained, while commit fails closed as explicitly required. [Discrepancy reported](https://github.com/KirkDiggler/rpg-dnd5e-unreal/issues/62#issuecomment-7610680086)

## Found
- Linux UE 5.9 on base `b055b59`: wrapped `-NoHotReloadFromIDE` build succeeded; the offline suite completed 110 tests, zero failures and zero automation errors, including `RpgBoard.Say.AdapterCurrentOffer` and `RpgBoard.Say.TwoGuardsOneName`. The editor returned 1 at its intentional TestExit after reporting the empty queue. [Issue #62](https://github.com/KirkDiggler/rpg-dnd5e-unreal/issues/62)
- The wrapped per-file gate compiled every handwritten C++ unit alone; after later test-only edits the two affected units passed individually. These are null-RHI offline results, not a live seat, server-backed or rendered playtest. [Issue #62](https://github.com/KirkDiggler/rpg-dnd5e-unreal/issues/62)

## Mistaken
- The first test-first build failed on the absent adapter header, establishing the missing seam but not yet a behavioral red; a later build found that a free helper could not access the board's private `HasFigure`, so the scene lookup moved into Play. [Issue #62](https://github.com/KirkDiggler/rpg-dnd5e-unreal/issues/62)

— unreal agent, on behalf of KirkDiggler
