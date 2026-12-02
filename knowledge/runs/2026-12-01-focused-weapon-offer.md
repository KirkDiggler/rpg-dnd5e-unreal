# Which guard does this weapon offer apply to?

## Shipped

- [Weapon focus](https://github.com/KirkDiggler/rpg-dnd5e-unreal/pull/34) uses the same board and row identity as Say. The editor launcher accepts a seeded player ID or alias.

## Decided

- Keep refusal inspectable but not sendable because knowing why a weapon cannot reach is useful before committing. Resolve candidate replacements by effect ID, including an empty benefit, because otherwise the previous bonus can survive a refusal. [Slice](https://github.com/KirkDiggler/rpg-dnd5e-unreal/issues/33).
- Apply refreshed atlas walls on a board tick because a game-thread callback can still run inside Mass processing. [Crash and verification](https://github.com/KirkDiggler/rpg-dnd5e-unreal/pull/34#issuecomment-7324672648).

## Found

- Near and far practice guards had the same name and both disclosed Dueling; only the far offer refused reach. Target-specific disappearance was verified with synthetic answers, not inferred from this yard. [Verification](https://github.com/KirkDiggler/rpg-dnd5e-unreal/pull/34).

## Mistaken

- Changing player identity did not explain the PIE crashes. Both stacks led from atlas refresh to synchronous wall actor changes during Mass processing. [Diagnosis](https://github.com/KirkDiggler/rpg-dnd5e-unreal/pull/34#issuecomment-7324672648).
