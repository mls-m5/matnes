# Savestates (ST1)

`saveMachineState(machine)` / `loadMachineState(machine, data)` i
`src/savestate.h` sparar och återställer hela maskinen mitt i körningen, även
mitt i en instruktion eller en OAM-DMA.

## Format (version 3; version 1 saknade DMC-läsaren, version 2 räknade DMC-timern i CPU-cykler)

Allt little endian:

| Fält | Storlek |
|---|---|
| `MNSS` | 4 |
| formatversion | u16 |
| ROM:ens CRC32 över PRG följt av CHR | u32 |
| region (0 NTSC, 1 PAL) | u8 |
| sektioner `CPU `, `MACH`, `PPU `, `APU `, `MAPR`, `CTRL` | tagg (4) + längd (u32) + data |

- `CPU `: register, mikrosteg och instruktionslatchar, avbrottslinjer och
  -latchar, cykelräknare, öppen buss och 2 KiB RAM.
- `MACH`: maskinens klockor, regional PPU-klockfas, stall och OAM-DMA-tillstånd.
- `PPU `: register, v/t/x/w, OAM, palett, CIRAM, rasterposition,
  skiftregister, sprite-pipeline, vblank/NMI-fönster och båda indexbilderna
  (RGB-bilderna byggs om från dem).
- `APU `: alla kanaler, frame counter med fördröjd skrivning, IRQ-flaggor och
  DMC-timern.
- `MAPR`: NROM PRG-RAM/CHR-RAM, eller FME-7:s kommandon, bankoffset, IRQ-räknare
  och RAM.
- `CTRL`: strobe, hållna knappar och skiftregister.

Varje komponent har `saveState(StateWriter&)` och `loadState(StateReader&)`
(`src/state_io.h`). Inläsningen kontrollerar storlekar och värdeintervall.
Fel ROM, fel region, fel version eller trasig data ger `StateError` med en
läsbar orsak och lämnar maskinen exakt som den var: laddningen tar först en
ögonblicksbild och rullar tillbaka om en senare sektion fallerar.
`inspectSavestate` läser huvud och sektionslängder, och `machineHash` hashar
RAM och senaste bild.

## Kontroll

```sh
matnes-check state-verify --rom SPEL.nes --frames 300 --more 200
```

Kommandot kör N bilder, sparar, kör M bilder och hashar. Sedan laddar det
tillståndet, kör samma M bilder igen och kräver samma hash och identiskt
tillstånd. Lokalt OK för Batman (Europa), Mr. Gimmick (Skandinavien) och Rostbit.
CTest: `test/savestate_test.cpp` testar Rostbit i NTSC och PAL, TROM apu och ett
syntetiskt FME-7-kort med IRQ och bankbyten. Det testar också laddning mitt i
en bildruta, i samma och i en ny maskin, fem laddningar i rad samt fel-ROM,
fel region, fel version, trunkering, extra data och en trasig PPU-sektion
(med återställning). `rostbit`-testet kör `state-verify` via CLI:t.
