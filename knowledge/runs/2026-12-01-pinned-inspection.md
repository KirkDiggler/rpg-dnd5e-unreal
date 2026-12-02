# Can I compare two guards without committing an attack?

## Shipped

- [Pinned inspection](https://github.com/KirkDiggler/rpg-dnd5e-unreal/pull/38) adds a second reader of the selected weapon offer. Pin the row, or focus the target and press I; Escape dismisses details first. This is a branch deliverable, not a release.

## Decided

- Pin the selector and candidate within the seat, not the name or the rendered answer, because identically named figures can have different offers and an old bonus can be withdrawn. [Inspection contract](https://github.com/KirkDiggler/rpg-project/issues/1393#issuecomment-7326351453).
- Project typed facts once per subject and format at the reader because compact and full inspection need different detail without separate eligibility rules. [Change](https://github.com/KirkDiggler/rpg-dnd5e-unreal/commit/7e76a12175580a6afa39ecc99f9555e1aa3e44af).

- The compact card shows a benefit ahead of its reason because it is for comparing candidates. The full reader keeps both. [Reader split](https://github.com/KirkDiggler/rpg-dnd5e-unreal/pull/38#discussion_r4762005073).
- Keep the pin across right-click cancellation and weapon re-arm because comparing offers should not require keeping the first weapon armed. [Pin lifetime](https://github.com/KirkDiggler/rpg-dnd5e-unreal/pull/38#discussion_r4762005073).
- Consume board clicks over panels because reading a panel should never act on the tile or figure behind it. [Input boundary](https://github.com/KirkDiggler/rpg-dnd5e-unreal/pull/38#discussion_r4762005073).
- Require a currently displayed figure because this reader inspects a visible candidate, not its last-seen shadow. Without one, the pinned reader says the offer is no longer current. [Visibility boundary](https://github.com/KirkDiggler/rpg-dnd5e-unreal/pull/38#discussion_r4762005073).

## Found

- In a disposable two-guard yard, both the keyboard and mouse pin kept the near guard’s *Available* details while the hovered far guard showed *target out of reach*. Reading and closing dispatched no attack, move or exit. Withdrawal and seat retirement were verified offline, not inferred from the screenshot. [Verification record](https://github.com/KirkDiggler/rpg-dnd5e-unreal/pull/38).

## Mistaken

- The existing control test enumerates discrete key bindings as well as guarding End Turn. Adding I required extending that expected set, not relaxing the guard. [Control regression](https://github.com/KirkDiggler/rpg-dnd5e-unreal/blob/7e76a12175580a6afa39ecc99f9555e1aa3e44af/Plugins/RpgWire/Source/RpgBoard/Private/Tests/RpgControlsTest.cpp).
