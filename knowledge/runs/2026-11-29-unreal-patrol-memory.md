# Run record — does the ghost give away the patrol?

## Shipped

- The Unreal board now releases patrol memory and its withdrawal at the seated observer’s completed step, using the sight channel for placement. [Patrol slice](https://github.com/KirkDiggler/rpg-dnd5e-unreal/issues/19)

## Decided

- Keep the seat’s observed position and standing apart from the motion ledger. A guard that is no longer in sight may still have a remembered position; an explicit withdrawal removes the ghost without requiring a regain. [Operator’s ruling and cases](https://github.com/KirkDiggler/rpg-dnd5e-unreal/issues/18#issuecomment-7262783921)
- `GetView` answers for now. If the record is already ahead of the requested cut, catch up and read again rather than showing a current view at an earlier landing. Do not guess where the guard was in an unsampled intermediate state. [Implementation plan](https://github.com/KirkDiggler/rpg-dnd5e-unreal/issues/18#issuecomment-7263620873)

## Found

- In the original walk the ghost appeared at hidden B (−2,8) on 5937 before the loss landing on 5942; it cleared on 6327 before the return landing on 6330. [Failing walk](https://github.com/KirkDiggler/rpg-dnd5e-unreal/issues/18#issuecomment-7262909422)
- On Linux UE 5.9.0 CL 60738873, no art, `local/ue-play`, the same disposable seat saw the live guard at A (−4,10) through frames 821–825. A turned grey on the landing at (−7,17), frame 826. A wait left the seat holding A. Grey A persisted through 920–924; on the landing at (−8,17), frame 925, A showed floor and the seat held the identity with no position. B showed floor in every sample. Thirteen actor/landing-change samples were checked against pixels; this was a builder walk, not an operator playtest. [Walk case](https://github.com/KirkDiggler/rpg-dnd5e-unreal/issues/19)

## Mistaken

- A test delivering everything in one tick missed two errors: a guard could start its patrol between deliveries, and the empty-cell correction could wait for an unrelated third step. Ticking between delivery and loss and adding that third step made both errors fail before the fix. The floor and history cases are separate. [Playback issue](https://github.com/KirkDiggler/rpg-dnd5e-unreal/issues/18)
