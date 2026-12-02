## Shipped
- A live addressed speech can open the speaker's current Say lines directly; the existing ChooseLine path remains the commit. [Slice](https://github.com/KirkDiggler/rpg-dnd5e-unreal/issues/45)

## Decided
- Bind the button to a story source, entry index and speaker member, not the label, because multiple guards sound alike and a seat reset reuses indices. Keep the reading surface intact across offer refreshes because the pointer is holding the sentence. [Slice](https://github.com/KirkDiggler/rpg-dnd5e-unreal/issues/45)
- Require member-to-member speech and an enabled line for the displayed speaker because hearing words is not an invitation and a pending-only line cannot answer. Recheck when pressed because stale controls outlive some offers. [Plan](https://github.com/KirkDiggler/rpg-dnd5e-unreal/issues/45#issuecomment-7338033687)

## Found
- On the isolated castle seat the captain's live answer showed Reply: clicking opened guest, stand-aside and greeting, without another verb. The stack's earlier hails were not offered again on join. [Preceding reader](https://github.com/KirkDiggler/rpg-dnd5e-unreal/pull/44)

## Mistaken
- A bound Slate visibility attribute was stale on a widget without a prepass. Setting Reply visibility directly on offer refresh made its eligibility independent of repaint. [Slice](https://github.com/KirkDiggler/rpg-dnd5e-unreal/issues/45)
