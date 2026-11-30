# Inspect a landing or a roll after it happened

## Shipped
- Development-only playback inspector: `rpg.play.inspector 1` opens recent floor/roll transitions; later pages look back within the current seat. It reads neither the raw record feed nor the player log to reconstruct timing. [Slice](https://github.com/KirkDiggler/rpg-dnd5e-unreal/issues/25)

## Decided
- Observe the existing release callbacks. A pending floor batch names the walk and destination of the matched own landing; a batch that finds no outstanding step does not invent a past cell or step. [Floor contract](https://github.com/KirkDiggler/rpg-dnd5e-unreal/pull/22)
- A roll ticket identifies the gate on an ordered history suffix, not the cause of every entry in it. Late history names its own receipt, and a release without a visible die is not a rendered settle. [Attack contract](https://github.com/KirkDiggler/rpg-dnd5e-unreal/pull/24)

## Found
- Linux UE 5.9.0: baseline 82 green; both new inspector cases red with no trace; 84 green with the trace. The board suite also passed with the inspector switched on; these are release observations, not pixel timings. [Named checks](https://github.com/KirkDiggler/rpg-dnd5e-unreal/issues/25)
- Booted a new solo practice yard without taking a swing: the HUD described 25 hexes received on join and no new floor drawn because the opening atlas already contained them. The owner’s equipped longsword had one available target. [Early look](https://github.com/KirkDiggler/rpg-dnd5e-unreal/issues/25)

## Mistaken
- Placing the developer overlay first displaced the bottom bar’s root slot; the existing `BarIsAnchoredToTheBottom` test caught it. The inspector no longer takes that slot. [Regression](https://github.com/KirkDiggler/rpg-dnd5e-unreal/issues/25)
