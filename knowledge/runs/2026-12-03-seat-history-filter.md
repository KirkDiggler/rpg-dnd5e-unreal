## Shipped
- The compact preview and local reader filter routine waits and generic hearing while retaining each seat story row and its source index; Show all events restores rows in delivered order, separate from developer Debug. [Issue #52](https://github.com/KirkDiggler/rpg-dnd5e-unreal/issues/52)

## Decided
- Use the seat's typed speech presence and existing typed wait classification, not sentence matching; disclosed words, names, addresses, rolls, narration and relocation remain visible. The checkbox changes visibility only, and a new reader starts filtered. [Issue #52](https://github.com/KirkDiggler/rpg-dnd5e-unreal/issues/52)

## Found
- Speech words have presence: absent means not caught, while present and empty is an authored empty line. Non-wait stays remain distinct from waits; retained opening story is marked catch-up before presentation. [Speech contract](https://github.com/KirkDiggler/rpg-api-protos/blob/main/dnd5e/api/session/v1alpha2/act.proto)
- The initial synthetic Slate test failed because both the wait and generic hearing appeared; the subsequent offline suite passed. These tests exercise widget trees and synthetic acts, not a live server or rendered operator walk. [Issue #52](https://github.com/KirkDiggler/rpg-dnd5e-unreal/issues/52)

## Mistaken
- A focus assertion initially checked an unattached widget without establishing focus; a hidden Slate test window now proves both the focus precondition and preservation across a toggle and seat reset. [Issue #52](https://github.com/KirkDiggler/rpg-dnd5e-unreal/issues/52)
