# Results matrix: game × platform (H)

Local matrix per H. It is filled in with measured values and blockers. The game goal
is ticked off only when G and H are met.

| Game | Platform | Picture | Audio | Input | Replay (native = WASM) | Performance | Blockers |
|---|---|---|---|---|---|---|---|
| Batman (Europe) | x86 Linux native | title, menu and first level render; 60 Hz mode default | NES mix via SDL, title music, 0 starvation | keyboard and SDL controller (not tried with a real display) | yes, 5 checkpoints / 900 pictures | 2.61 ms mean, p99 3.17 ms (LTO) | G reference comparison, playthrough |
| Batman (Europe) | WASM (Node) | picture hash = native | API tested | API tested | yes | 4 s / 900 pictures in Node | real browser not tried |
| Mr. Gimmick (Scandinavia) | x86 Linux native | intro, island map and the game with status bar in PAL; PAL locked default | NES mix | as above | not run yet | 2.43 ms mean, p99 2.66 ms (LTO) | G reference comparison, playthrough; NTSC mode wrong (IRQ split) |
| both | Raspberry Pi Zero 2 W | NOT MEASURED | NOT MEASURED | NOT MEASURED | NOT MEASURED | NOT MEASURED | hardware missing here |
| both | real browser | NOT TRIED | NOT TRIED | NOT TRIED | – | NOT MEASURED | Chromium libraries missing here |
