## Shipped
- Released live speech appears immediately in delivery order in a bounded trailing window, with independent reading time and the full account in Just happened. [PR](https://github.com/KirkDiggler/rpg-dnd5e-unreal/pull/56)

## Decided
- Speech is an ongoing conversation, not a slideshow: append each released line without waiting for the previous timer, age rows out of the preview only, and protect the hovered row and its exact Reply target. Keep open-reader and catch-up suppression; do not change march or network timing. [Operator ruling](https://github.com/KirkDiggler/rpg-dnd5e-unreal/issues/55#issuecomment-7370209410)
- This supersedes the serial eight-second queue in the [earlier reader decision](https://github.com/KirkDiggler/rpg-dnd5e-unreal/blob/main/knowledge/runs/2026-12-02-read-speech.md); eight seconds now applies independently to each row off-hover. [PR](https://github.com/KirkDiggler/rpg-dnd5e-unreal/pull/56)

## Found
- In a disposable exchange, an offered line was submitted by RPC. The client delivered the player line and answer in the same frame; widget releases were 1 ms apart in the event log. A 10 fps recording showed both fully readable together, in order. Widget release is not paint: the recording bounds what was painted at its frame cadence, and its clock differs from the event log, so this is not a wall-clock receipt-to-paint measurement. [Rendered receipt](https://github.com/KirkDiggler/rpg-dnd5e-unreal/pull/56#issuecomment-7370820926)
- The operator tried the window and reported it “worked good.” Hover and stale Reply stability were exercised synthetically in Slate, not verified by that live exchange or implied by the operator pass. [Operator pass](https://github.com/KirkDiggler/rpg-dnd5e-unreal/pull/56#issuecomment-7370890597)

## Mistaken
- Close client delivery did not mean close presentation: the previous FIFO could hold the answer behind the preceding line's eight-second reading time, or longer under hover. Receipt timestamps alone were not pixel or click latency. [Issue](https://github.com/KirkDiggler/rpg-dnd5e-unreal/issues/55)
