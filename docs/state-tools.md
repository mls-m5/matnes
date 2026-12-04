# ST3: verktyg för tillstånd på kommandoraden

Byggt på ST1:s `saveMachineState`/`loadMachineState`/`inspectSavestate`
(`docs/savestates.md`). Koden finns i `src/state_tools.*`, och `matnes-check`
skickar underkommandot `state` vidare dit.

```sh
matnes-check state save --rom R.nes --frames N --out S.mnss [--region ntsc|pal]
matnes-check state load --rom R.nes --state S.mnss [--frames N] [--ppm UT.ppm]
matnes-check state info --state S.mnss
matnes-check state diff --rom R.nes --state A.mnss --state B.mnss
matnes-check state dump --rom R.nes --state S.mnss --dir KATALOG
```

- **save** kör N bilder från kallstart och skriver tillståndet atomiskt
  (`.tmp` som döps om). Maskinhashen skrivs på stderr.
- **load** bygger maskinen i tillståndets region, laddar det, kör eventuellt N
  bilder till och skriver PC, bildnummer och hash. Med `--ppm` skrivs även
  bilden. Fel ROM eller region ger ett tydligt fel och exitkod 1.
- **info** visar formatversion, ROM-CRC, region och sektionernas storlek.
- **diff** laddar båda tillstånden i varsin maskin och listar skillnaderna:
  - CPU-register och cykler
  - RAM `$0000–07FF`
  - PRG-RAM `$6000–7FFF` (som mappat)
  - PPU: CTRL, MASK, STATUS, `v`/`t`/`x` och OAMADDR
  - palett, OAM och CIRAM
  - mapperns tillståndsrad

  Varje område visar högst 64 rader plus "… N more". Identiska tillstånd ger
  `no differences`.
- **dump** skriver råa `.bin` per område:
  - `ram.bin` (2 KiB)
  - `prg-ram.bin` (8 KiB, bara om `$6000–7FFF` är läsbart)
  - `vram.bin` (CIRAM, 2 KiB)
  - `oam.bin` (256)
  - `palette.bin` (32)
  - `chr-ram.bin` (8 KiB som mappat, bara för kort med CHR-RAM)

Allt läses via `peek` och PPU:ns sidoeffektsfria vyer.

## Test

`test/state_cli.cmake` (CTest `state_cli`) arbetar med det egna programmet
`controller`:
- Sparar efter 20 och 30 bilder. Att ladda 20-bildstillståndet och köra 10
  bilder till ger **exakt** 30-bildstillståndets hash.
- `info` och `diff` (bildräknaren `$0012` skiljer sig, och ett tillstånd mot
  sig självt ger inga skillnader).
- Storleken på alla dumpfiler.
- Felfall: fel ROM, saknade flaggor, okänd åtgärd.
