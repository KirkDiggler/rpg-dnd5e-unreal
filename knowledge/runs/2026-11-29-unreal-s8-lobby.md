# Run — 2026-11-29 — Unreal S8 lobby

Slice [rpg-project#1324](https://github.com/KirkDiggler/rpg-project/issues/1324) of [rpg-project#1237](https://github.com/KirkDiggler/rpg-project/issues/1237). Base: Unreal `main` [`e623b52`](https://github.com/KirkDiggler/rpg-dnd5e-unreal/commit/e623b52dcab1de2bbee78e5cee89cf246f689668).

## Shipped

- Generated v0.1.296 drives the character and lobby wire; the client uses character select, join-code entry and the lobby stream before opening the same play board as the developer switches — [PR B scope](https://github.com/KirkDiggler/rpg-project/issues/1324#4-path).
- `scripts/play.sh lobby` runs the draft-to-seat flow without seat switches, gathering the three lobby and first-play frames — [PR B scenario](https://github.com/KirkDiggler/rpg-project/issues/1324#4-path).

## Decided

- Use the `StartEncounter` encounter ID and the character's own ID for the new seat; use `GetSeat(character)` only to find a pre-existing seat — [seat ruling](https://github.com/KirkDiggler/rpg-project/issues/1324#issuecomment-7249140852).
- Use the engine's existing `FinalizeDraft` refusal until `ValidateDraft` is served: read its missing fields in order, show engine-named choices inside each affected field, and expose editable ability scores — [draft gap](https://github.com/KirkDiggler/rpg-project/issues/1324#issuecomment-7248851685).

## Found

- The fixture at `1ec36d9` answers an empty finalization with `missing: [name race selection or race choices class selection or class choices background selection or background choices ability scores]` — [fixture provider PR](https://github.com/KirkDiggler/rpg-api/pull/1306).

## Mistaken

- On the first live start, Board cancelled a gRPC context using a different module's linked runtime; moving construction, cancellation, and destruction to Wire leaves each context with a single runtime — [binary boundary rule](https://github.com/KirkDiggler/rpg-dnd5e-unreal/blob/e623b52dcab1de2bbee78e5cee89cf246f689668/CLAUDE.md#where-things-are).
