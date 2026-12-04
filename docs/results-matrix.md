# Resultatmatris: spel × plattform (H)

Lokal matris enligt H. Den fylls i med mätvärden och blockerare. Spelmålet
kryssas först när G och H är uppfyllda.

| Spel | Plattform | Bild | Ljud | Input | Replay (native = WASM) | Prestanda | Blockerare |
|---|---|---|---|---|---|---|---|
| Batman (Europa) | x86 Linux native | titel, meny och första banan renderas; 60 Hz-läge standard | NES-mix via SDL, titelmusik, 0 svält | tangentbord och SDL-handkontroll (ej provat med riktig skärm) | ja, 5 kontrollpunkter / 900 bilder | 2,61 ms medel, p99 3,17 ms (LTO) | G-referensjämförelse, genomspelning |
| Batman (Europa) | WASM (Node) | bildhash = native | API testat | API testat | ja | 4 s / 900 bilder i Node | riktig webbläsare ej provad |
| Mr. Gimmick (Skandinavien) | x86 Linux native | intro, ö-karta och spelet med statusrad i PAL; PAL låst standard | NES-mix | som ovan | ej körd ännu | 2,43 ms medel, p99 2,66 ms (LTO) | G-referensjämförelse, genomspelning; NTSC-läge felaktigt (IRQ-delning) |
| båda | Raspberry Pi Zero 2 W | EJ MÄTT | EJ MÄTT | EJ MÄTT | EJ MÄTT | EJ MÄTT | hårdvara saknas här |
| båda | riktig webbläsare | EJ PROVAT | EJ PROVAT | EJ PROVAT | – | EJ MÄTT | Chromium-bibliotek saknas här |
