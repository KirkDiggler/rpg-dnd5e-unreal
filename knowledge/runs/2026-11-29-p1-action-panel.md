# Run — 2026-11-29 — Asset pipeline P1 action panel

Slice [rpg-project#1334](https://github.com/KirkDiggler/rpg-project/issues/1334) of [rpg-project#1331](https://github.com/KirkDiggler/rpg-project/issues/1331). Base: Unreal client `main` at [`584bccb`](https://github.com/KirkDiggler/rpg-dnd5e-unreal/commit/584bccb94536041b424f0b9dca385fbd179384d2).

## Shipped

- The panel dispatches the selected declaration, shows the engine's Activate and Say words, and resolves the optional HUD skin from the store manifest — [PR C contract](https://github.com/KirkDiggler/rpg-project/issues/1334#4-path).

## Decided

- Say carries the exact offered option revision and keeps pending rows disabled, not spendable — [Speak revision ruling](https://github.com/KirkDiggler/rpg-project/issues/1334#issuecomment-7251918707).

## Found

- The opening castle offer has enabled Dash, Disengage, Dodge and Hide, disables Help, and gives the pedlar two authored lines — [gate contract](https://github.com/KirkDiggler/rpg-project/issues/1334#4-path).
- UE logs a config-import error for the already tracked project ID — [reported gap](https://github.com/KirkDiggler/rpg-project/issues/1334#issuecomment-7252066234).

## Mistaken

- The first debug pass handled figure and option commands without registering them; registering them in the game module lets the castle gate exercise both inputs — [castle gate](https://github.com/KirkDiggler/rpg-project/issues/1334#4-path).

## Operator fix round

- A Slate press reached the original button, but a panel refresh replaced the button before release and the click count stayed zero; retaining row widgets preserves the capture. The disabled Help slot consumes the panel click without arming or sending it — [operator fix contract](https://github.com/KirkDiggler/rpg-project/issues/1334#issuecomment-7252929882).
- The frame and action bar share an overlay slot's rectangle, the events are outside that rectangle, and the HUD oracle checks the box draw and both rectangles rather than inferring them from texture color alone — [operator fix contract](https://github.com/KirkDiggler/rpg-project/issues/1334#issuecomment-7252929882).
