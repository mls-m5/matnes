# G-stöd: replay med kontrollpunkter

G:s acceptans för Batman och Mr. Gimmick görs mot en referensemulator med
ägarens egna dumpar. Verktygen här gör körningarna **reproducerbara och
jämförbara**. De kodar inte in några antagna spelvärden: förväntade värden
fastställs mot en referenskörning.

## Kontrollpunkter

En kontrollpunktsfil (`.checkpoints`) namnger bilder i en `.mnr`-inspelning
(ST2), en per rad: `bild namn`, med `#`-kommentarer och strikt ökande bilder.
Bild 0 är starttillståndet. Vid varje kontrollpunkt skrivs den deterministiska
kärnstatusen som `nyckel=värde`. Raden innehåller varken versionstext eller
väggklocka, så lika emulering ger lika text på alla plattformar:

| Fält | Innehåll |
|---|---|
| `pc a x y p sp cyc` | CPU-register och cykelräknare |
| `ram` | FNV-1a 64 över `$0000–07FF` |
| `prgram` | FNV-1a 64 över `$6000–7FFF` som mappat (omappat skiljs från 0) |
| `mapper`, `irq` | mapperns tillståndsrad (FME-7: kommando, PRG/CHR-banker, CIRAM-läge, IRQ-räknare och flaggor) och IRQ-linjen |
| `ppu v t raster` | PPUCTRL/MASK/STATUS, `v`/`t`, scanline:dot |
| `picture` | FNV-1a 64 över senaste färdiga **palettindexbild**, före RGB och shader |

## Kommandon

```sh
# Spela in (eller F12 i native, "Spela in" på webben):
matnes-check frames --rom ROM.nes --frames N --ppm sist.ppm --hold ... --record spel.mnr
# Kör och skriv status per kontrollpunkt:
matnes-check replay --rom ROM.nes --play spel.mnr --checkpoints spel.checkpoints --out native.txt
# Samma replay i WASM (efter emcmake-bygget av webben):
node tools/replay-wasm.cjs build/wasm/site ROM.nes spel.mnr spel.checkpoints > wasm.txt
# Jämför: exitkod 1 och första avvikande kontrollpunkt med fälten som skiljer
matnes-check replay --rom ROM.nes --play spel.mnr --checkpoints spel.checkpoints --expect wasm.txt --out igen.txt
```

Ett avvikelsemeddelande ser ut så här:

```text
first difference at checkpoint both-pads (frame 60):
  ram: expected 0000000000000000, got DB3355BC50E79956
```

Kärnfunktionerna finns i `src/checkpoints.*` (`coreStatus`, `replay` och
`firstDifference`). WASM-exporterna är `matnes_replay_rom` och
`matnes_replay_demo`.

## Verifierat

- **Eget CC0-program** (`test/data/controller.mnr`, `.checkpoints` och
  `.golden`), med kontrollpunkterna start, B hållen, båda handkontrollerna och
  slut:
  - CTest `replay_cli`: native ger exakt golden-filen. En ändrad golden-fil
    ger "first difference at checkpoint both-pads (frame 60)", och en
    inspelning för fel ROM avvisas.
  - Pages-rökskriptet kör samma replay i WASM och kräver **identisk** text.
  - `test/checkpoints_test.cpp` testar parsern och diffen.
- **Batman (Europa), lokalt med ägarens dump**, 60 Hz-läge: ett 900 bilder
  långt replay (titel → Start → första banan → gå höger, hopp, skott) med
  fem kontrollpunkter (0, 300, 500, 700, 900). Native (Debug, 17 s) och WASM
  (Release, Node, 4 s) gav **identiska** värden vid alla fem: CPU, RAM,
  PRG-RAM, FME-7-banker och IRQ, PPU och bildhash. Inspelningen och
  kontrollpunkterna är privata och ligger inte i Git.

## Återstår i G (ägaren och referensemulatorn)

- Spela in genomspelningar för båda spelen med kontrollpunkter vid alla
  banövergångar och slutet. Ta referensbilder och -positioner från samma scen
  i referensemulatorn.
- Jämför musik och effekter i PAL och i 60 Hz-läget, och verifiera på Pi och
  i en riktig webbläsare med ljud och handkontroll.
- Vid en avvikelse: rapportera första avvikande bild (via `--expect` eller
  DBG2) och lägg till ett syntetiskt regressionstest när felet är isolerat.
