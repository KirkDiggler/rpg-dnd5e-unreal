# Recovering a missed reply in the castle

## Shipped

- For operator play, not merged: Say sends an offered line, and the compact cues open the retained seat story at the chosen entry. [Slice](https://github.com/KirkDiggler/rpg-project/issues/1355)

## Decided

- Keep the original line, its persuasion check, the table pick and the spoken answer distinct and in delivery order; relate them by the engine's act tag, not by delivery ID or speaker. [Player brief](https://github.com/KirkDiggler/rpg-project/issues/1237#issuecomment-7260606050)
- A patrol step or unrelated table pick belongs in history, not in one of the three shortcuts: the first live round displaced the entire conversation before it could be clicked. [Selection test](../../Plugins/RpgWire/Source/RpgBoard/Private/Tests/RpgHistoryViewTest.cpp)

## Found

- On `local/ue-play`, Mira's persuasion was 18 against DC 5 (kept 19, modifier −1); the Commoner's own table die was 5 on d100. Selecting the reply recovered both without consulting the developer record. On a second seat run with the cue art unavailable, a different 17 and d100:58 appeared through the same reader. [Experiment](https://github.com/KirkDiggler/rpg-project/issues/1355)

## Mistaken

- Passing the eight-row retention test was not evidence that the player could find a missed line: unrelated table answers took all three shortcuts. The failing cue-selection test now includes later patrol traffic. [Regression](../../Plugins/RpgWire/Source/RpgBoard/Private/Tests/RpgHistoryViewTest.cpp)
