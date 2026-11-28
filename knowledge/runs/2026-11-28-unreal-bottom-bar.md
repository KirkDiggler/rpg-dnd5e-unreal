# Run — 2026-11-28 — Unreal S7 bottom bar and History

Slice [rpg-project#1308](https://github.com/KirkDiggler/rpg-project/issues/1308) of story [rpg-project#1237](https://github.com/KirkDiggler/rpg-project/issues/1237). Base: client `main` at [`60b7306`](https://github.com/KirkDiggler/rpg-dnd5e-unreal/commit/60b7306).

## Shipped

- The seated story stream drives the last-eight History above a bottom control bar; the raw record is available only on the developer Debug tab — [R19/R20](https://github.com/KirkDiggler/rpg-project/blob/main/ideas/unreal-client/interaction.md#rulings).
- Castle captures the bar at opening and History after both a walk and Wait; the frame checks read the panel rects, displayed lines, and cumulative Wait — [T4](https://github.com/KirkDiggler/rpg-project/issues/1308).

## Decided

- Prove Alice's action at the walk shot and the complete displayed tail at the post-Wait shot; never pin an older line into the newest eight — [T4 ruling](https://github.com/KirkDiggler/rpg-project/issues/1308#issuecomment-7247019148).

## Found

- The pinned Castle Wait yields 28 newer acts before the post-Wait shot; Alice's wait is present in the cumulative log but not the visible tail — [Castle finding](https://github.com/KirkDiggler/rpg-project/issues/1308#issuecomment-7247019148).

## Mistaken

- Initial Exit cancelled a gRPC call across modules; the wire reader now owns the context, cancellation, and worker join — [rpg-project#1308](https://github.com/KirkDiggler/rpg-project/issues/1308).
