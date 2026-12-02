# Can a solo host leave the old run without starting another?

## Shipped

- [Abandon run](https://github.com/KirkDiggler/rpg-dnd5e-unreal/pull/36) offers a confirmed exit from Rejoin to Create/Join with the same character.

## Decided

- Recheck the original solo host, character, lobby and encounter at confirmation because another player or a different seat may have arrived since the prompt. Check both room and seat after a lost reply because neither alone proves the original run ended. [Acceptance](https://github.com/KirkDiggler/rpg-dnd5e-unreal/issues/35).
- Stop after abandoning because Restart explicitly requests a replacement and Abandon does not. [Flow](https://github.com/KirkDiggler/rpg-dnd5e-unreal/pull/36).

- Check solo membership when Play builds the offer, not only on confirmation, because a shared party should not see Abandon in the first place. Clear cached Rejoin and room identity on confirmation failure because either may now describe a different seat; reselecting gets fresh evidence. [Review](https://github.com/KirkDiggler/rpg-dnd5e-unreal/pull/36#discussion_r4763442760).

## Found

- On a disposable solo castle seat, Keep run preserved the encounter; confirming Abandon cleared both active lobby and seat and kept the selected character. Lost acknowledgement was exercised offline. [Verification](https://github.com/KirkDiggler/rpg-dnd5e-unreal/pull/36).

## Mistaken

- A separate worktree did not prevent UBT from attempting editor hot reload. Building with `-NoHotReloadFromIDE` isolated the gate without closing the operator's editor. [Build context](https://github.com/KirkDiggler/rpg-dnd5e-unreal/pull/36).
