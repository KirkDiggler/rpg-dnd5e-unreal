## Shipped
- The compact reader shows the released speech sentence and opens history at the selected utterance. [PR](https://github.com/KirkDiggler/rpg-dnd5e-unreal/pull/44)

## Decided
- Keep the speech button outside the rebuilt shortcuts because a later arrival must not replace the widget under the pointer. Give each utterance eight seconds off-hover, in arrival order, because multiple guards can speak before the player finishes one sentence. [Slice](https://github.com/KirkDiggler/rpg-dnd5e-unreal/issues/42)
- Reuse the full reader for details because reading is not choosing a line. Use typed speech rather than display text because the march's words are a separate presentation act. [March](https://github.com/KirkDiggler/rpg-dnd5e-unreal/issues/43)

- Speech received while full history is open is appended there, not queued as a second toast when the reader closes, because the player already has the full account open. [Review](https://github.com/KirkDiggler/rpg-dnd5e-unreal/pull/44#discussion_r4765740564)

- Read retained `GetStory` pages before streaming from the last whole ID because replay and live envelopes look identical on a fresh subscription. Keep recovered speech in history but out of the toast queue. [Scope decision](https://github.com/KirkDiggler/rpg-dnd5e-unreal/issues/42#issuecomment-7337590274)

## Found
- Three NPCs hailed the seat in the castle, but only the captain currently offered lines. The captain's full speech stayed visible through both other hails in the hover walk. [Verification](https://github.com/KirkDiggler/rpg-dnd5e-unreal/pull/44)

- Rejoined the same castle seat: old hails remained in history without a popover, then a new greeting and the captain's live reply appeared in order. The offline gRPC fixture covered multi-page, same-ID siblings, a gap act, lag, and retention resets. [Review](https://github.com/KirkDiggler/rpg-dnd5e-unreal/pull/44#discussion_r4765740552)

## Mistaken
- The previous compact cue logged the full sentence but displayed the speaker and event kind; seeing the words in the log did not mean a player could read them. [Baseline](https://github.com/KirkDiggler/rpg-dnd5e-unreal/issues/42)
