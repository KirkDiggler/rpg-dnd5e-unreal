# Run record — the floor at the blind corner

## Shipped

- The joining atlas seeds known floor. During play the board adds immutable cells from the seat’s own story, released by completed player steps. A later atlas refresh still serves walls but cannot add floor. [Floor experiment](https://github.com/KirkDiggler/rpg-dnd5e-unreal/issues/21)

## Decided

- Join the independent streams by the declared record ordering key, not a count of path positions or adjacency of packets. Keep only outstanding animated-step boundaries and story batches waiting for record delivery. If the observation arrives after the step has already landed, show it when received rather than rewinding or waiting for another step. [Pinned act contract](https://github.com/KirkDiggler/rpg-api-protos/blob/v0.1.296/dnd5e/api/session/v1alpha2/act.proto#L30-L46)
- Retain the observer and the relaying members on a floor observation. Being shown a friend’s discovery is not learning those cells for one's own map. [Perception contract](https://github.com/KirkDiggler/rpg-api-protos/blob/v0.1.296/dnd5e/api/session/v1alpha2/act.proto#L1049-L1059)

## Found

- The two saved castle walks contain three personal region-cell batches, five hexes each; (−4,10) occurs only in the third. Each walk-segment endpoint and cell observation matched the record ordering key on both disposable seats. Unreal had been dropping the cell payload entirely. No new wire field was needed. [Receipt check](https://github.com/KirkDiggler/rpg-dnd5e-unreal/issues/18#issuecomment-7264418845)
- Linux Unreal 5.9.0 CL 60738873: the two new tests failed on the old projection (78 passed, 2 failed) and passed on the new one (80 passed, 0 failed). Actual board ticks released only that landing’s five hexes in both stream orders, with a final atlas injected. All 32 hand-written units compiled independently. A fresh solo seat is at (−5,15) with 139 known hexes and (−4,10) still unknown. This is not a post-change pixel or operator verdict. [Try-it case](https://github.com/KirkDiggler/rpg-dnd5e-unreal/issues/21)

## Mistaken

- A walk path's length is not a count of new footsteps: in the castle’s second and third segments it includes the previous endpoint. Releasing on a count derived from these lengths would postpone later discoveries. [Captured segments](https://github.com/KirkDiggler/rpg-project/issues/1351#issuecomment-7262568192)
