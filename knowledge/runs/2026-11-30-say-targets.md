# Can I point at the right Guard before choosing my words?

## Shipped

- [Say target selection](https://github.com/KirkDiggler/rpg-dnd5e-unreal/issues/27) joins the engine’s offered lines to displayed creature figures. Menu preview and selection are local; choosing the available line dispatches the existing `Speak` request. No server or schema change.

## Decided

- Use the [offered member and option](https://github.com/KirkDiggler/rpg-api-protos/blob/v0.1.296/dnd5e/api/session/v1alpha1/types.proto#L1817-L1866), never the printed name, because two offered people can both be named Guard. Only a currently drawn figure can be ringed: a pending sighting or a ghost is not a second target.
- Draw a separate non-colliding ring following the animated body, because changing the figure's tint would compete with its stance and standing. The active turn marker is independent. Focus previews; selection stays bright while reading.

## Found

- In the [two-Guard early look](https://github.com/KirkDiggler/rpg-dnd5e-unreal/issues/27), both visible roster names were Guard. One offered “Who keeps this door?”, the other “Who watches the yard?”. Before Say neither had a ring; on Say both rings were cyan. Hovering each corresponding row produced a thick gold ring under just that body. No `Speak` dispatched in this preview; this is not an operator playtest verdict.
- The tests went from 84 passing and two failing to 86 passing. The new board tests distinguish ID, stale revision, waiting line, local vs dispatched input, figure vs ghost and ring motion; the wire test requires waiting to stay distinct from ineligible. [Slice acceptance](https://github.com/KirkDiggler/rpg-dnd5e-unreal/issues/27).

## Mistaken

- The [merged build](https://github.com/KirkDiggler/rpg-dnd5e-unreal/commit/526b3c3) could already talk to a clicked creature. Starting it as a seeded bard did not make targets visible. The discriminating early check is **before** saying anything: see both rings, then see exactly one brighten when focusing a name.
