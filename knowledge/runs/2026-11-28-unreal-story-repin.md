# Run — 2026-11-28 — Unreal S7 story re-pin

Slice [rpg-project#1308](https://github.com/KirkDiggler/rpg-project/issues/1308) of story [rpg-project#1237](https://github.com/KirkDiggler/rpg-project/issues/1237). Base: client `main` at [`5e7a8ce`](https://github.com/KirkDiggler/rpg-dnd5e-unreal/commit/5e7a8ce).

## Shipped

- The client generates from `v0.1.294` via `protos.ref`; the README and fixture test reference the matching rpg-api server at `cf7c60e` — [rpg-api#1303](https://github.com/KirkDiggler/rpg-api/pull/1303).

## Decided

- Re-pin before implementing S7, keep generated code untracked, and make the pinned server reproducible from the README — [re-pin ruling](https://github.com/KirkDiggler/rpg-project/issues/1308#issuecomment-7246195588).

## Found

- Both store modes pass 46 serverless / 54 fixture-backed tests, 24 per-file compiles, and all four scenario gates; the new generated fields are additive material channel data in the session schemas — [rpg-project#1308](https://github.com/KirkDiggler/rpg-project/issues/1308).

## Mistaken

- The first unmounted Walk lost the fixture when the outer gate runner ended. Keeping the fixture alive for the independently bounded run produced a fresh green Walk and Castle without source changes — [rpg-project#1308](https://github.com/KirkDiggler/rpg-project/issues/1308).
