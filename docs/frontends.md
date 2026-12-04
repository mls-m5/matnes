# D1 och WEBBDEMO: frontenderna kör den gemensamma maskinen

## EmulatorSession (C++, gemensam)

`src/emulator_session.*` är den enda emuleringsvägen för native och webb.
Den innehåller ingen GL, ljudenhet, väggklocka eller fil-I/O; frontenden ger
tid, knappar och ROM-bytes.

- `load(bytes|RomData, RegionMode)` ersätter den gamla maskinen. Vid fel finns
  ingen maskin kvar, och `error()` förklarar varför. Ett misslyckat försök kan
  alltså inte lämna en tick-loop mot en förstörd maskin.
- `RegionMode::Hz60` är **standard** (ägarens beslut i F): NTSC-maskin för alla
  ROM:ar, även de europeiska. `Pal50` ger PAL-maskinen, och `Profile` ger
  kortprofilens region.
- `advance(nu)` emulerar de bilder som är på tur enligt `FramePacer` och
  returnerar antalet. `stepPicture()` kör exakt en bild. Varje bild har en hård
  cykelbudget; om den överskrids laddas maskinen ur.
- `setPaused`, `reset` och `unload` släpper alla knappar. Paus och omladdning
  nollställer regulatorn, så ingen ikappkörning sker.
- `setBetweenPictures(hook)` är den enda platsen där frontenden får spara eller
  ladda tillstånd, spela in input eller fylla en rewind-buffert (ST3). Den
  anropas efter varje hel bild, aldrig mitt i en.
- Ljudkön kommer med E4; den ska nollställas på samma ställen.

### FramePacer: låst till skärmen

Varje skärmuppdatering lägger `förfluten tid × bilder/s` till en skuld och kör
det avrundade antalet bilder (0–2). Resten kläms till ±0,45. Effekten:

- **60 Hz-läget på 60 Hz (eller 59,94 Hz):** exakt en ny bild per uppdatering,
  utan luckor eller dubbletter. Maskinen går 0,17 % långsammare än 60,0988 Hz,
  och ljudet resamplas efter faktisk fart när det finns (E4/F).
- **120/144 Hz:** varje bild visas mer än en gång och ingen hoppas över.
- **PAL på 60 Hz:** cirka 500 bilder på 600 uppdateringar. På 50 Hz blir det
  exakt en per uppdatering.
- **Sen callback eller dold flik:** högst 2 bilder och ingen storm.

Bildfrekvensen beräknas som `master / ppuDivider / dots per bild`: NTSC
60,0988 och PAL 50,0070 bilder/s. Fullständig mätning av presentation
(steg F) återstår; detta är D1:s grund.

## Native: `matnes`

```sh
matnes                      # testmönstret som tidigare
matnes ROM.nes [--region 60hz|pal|profile] [--exit-after N]
```

- Tangentbord: piltangenter, `X` = A, `Z` = B, höger Shift/Backsteg = Select,
  Enter = Start, `P` paus, `R` reset, Esc avslutar. Knapparna släpps när
  fönstret tappar fokus.
- Den första SDL-handkontrollen fungerar också: D-pad eller vänster spak. Den
  nedre ansiktsknappen är B och den högra A.
- Loopen läser input, kör `advance(nu)`, ritar den senaste hela bilden och
  anropar `SDL_GL_SwapWindow` med vsync. Utan vsync (t.ex. offscreen) väntar
  loopen 1 ms i stället för att spinna.
- `--exit-after N` avslutar efter N bilder och skriver bildnummer, RAM
  `$0010..0013` och `$6000`.

CTest `native_cli` (när `MATNES_BUILD_GUI=ON`) kör den riktiga frontendloopen
huvudlöst med `SDL_VIDEODRIVER=offscreen`:
- A1-röktestet ger `pictures=5 $0010=42`.
- TROM-programmet `controller` passerar självtestet (`$6000=00`) i både
  60 Hz- och PAL-läge.
- En saknad ROM ger fel.

## Webb

- Sidan laddar WASM och startar direkt **demon** (WEBBDEMO): det egna
  CC0-programmet `examples/tests/controller.asm`. CMake bäddar in källtexten
  (`web_demo_rom.h`), och den assembleras i WASM vid start, så inget
  värdverktyg behövs i Emscripten-bygget och ingen ROM-fil publiceras.
- `requestAnimationFrame` anropar `matnes_frame(t)`, som emulerar enligt
  regulatorn och ritar den senaste hela spelbilden med samma GL-renderare som
  native. Renderaren byggs om vid varje laddning, så att en gammal bild aldrig
  visas för en ny maskin.
- Tangentbordet är detsamma som native. `blur` och dold flik släpper alla
  knappar. Paus/Fortsätt och Återställ finns som knappar.
- Bildtakt: 60 Hz (standard), 50 Hz PAL eller kortprofilens region. Valet
  gäller nästa ROM.
- Filväljaren finns kvar, och ROM-filer lämnar aldrig webbläsaren.
- API: `matnes_load(data, size, choice)` (0 = 60 Hz, 1 = PAL, 2 = profil),
  `matnes_load_demo`, `matnes_frame`, `matnes_step_pictures`,
  `matnes_set_buttons`, `matnes_set_paused`, `matnes_reset`, `matnes_region`,
  `matnes_pictures_per_second`, `matnes_picture_number`,
  `matnes_picture_checksum`, `matnes_read_ram`, `matnes_description` och
  `matnes_error`.

Pages-rökskriptet (Node, utan WebGL):
- A1 via webb-API:t med alla tre val. Ett okänt val ger fel.
- Demon i 60 Hz och PAL: en icke-tom bild efter 20 bilder. När B hålls i 30
  bilder flyttas spriten från 120 till 148–151 (C4 genom webbens API).

Inte verifierat i en riktig webbläsare här: den lokala Playwright-Chromium
saknar systembibliotek (`libnspr4` m.fl.). WebGL-delen är densamma som före D1.

## Tester

`test/emulator_session_test.cpp`:
- Bildfrekvenser per region.
- 600 av 600 vid 60 och 59,94 Hz, 120/144 Hz utan överhopp, PAL på 60 och
  50 Hz, samt sen callback och paus.
- Sessionens laddning, regionval, paus som släpper knappar och felaktig ROM.

## ST3 i frontenderna: snabbspar, spola tillbaka och inspelning

Logiken finns i `EmulatorSession`, så att native och webb delar den. Allt sker
**mellan bilder** via agent3:s `saveMachineState`/`loadMachineState` (ST1) och
`Recording`/`InputRecorder` (ST2). Det finns inga specialfall i kärnan.

- **Platser:** tio platser i minnet (`saveSlot`, `loadSlot`, `importSlot`).
  Ett felaktigt tillstånd, fel ROM eller fel region ger fel och lämnar både
  maskinen och platsen orörda. Laddning släpper knapparna och tömmer
  ljudkön.
- **Spola tillbaka:** ett tillstånd var 120:e bild (2 s vid 60 Hz) i en ring
  om 60 (cirka 2 minuter, ~130 KB per tillstånd). Varje `rewindStep()` går ett
  tillstånd bakåt; den äldsta punkten ligger kvar.
- **Inspelning:** `startRecording()` sparar ett starttillstånd, ROM-CRC och
  region, och därefter de knappar frontenden faktiskt satt per bild.
  `stopRecording()` ger `.mnr`-text. `play(recording)` kontrollerar ROM och
  region, laddar starttillståndet och styr knapparna tills inspelningen är
  slut; under tiden ignoreras live-input.

### Native

| Tangent | Funktion |
|---|---|
| 0–9 | välj plats (visas i fönstertiteln) |
| F5 / F9 | spara / ladda plats; sparas även som `ROM.slotN.mnss` bredvid ROM:en och läses därifrån om platsen är tom |
| Tab (håll) | spola tillbaka, cirka 6 tillstånd per sekund |
| F12 | starta/stoppa inspelning, som skrivs till `ROM.N.mnr` |
| F11 / Shift+F11 | lås RAM-sökningens kandidater (högst 16) på nuvarande värde / lås upp alla |

`matnes ROM --play REC.mnr` spelar upp en inspelning. RAM-sökningens filter
är F7 ökat, F8 minskat, F10 oförändrad och Shift+F10 ändrats; F9 laddar en
plats.

### Webb

Webbläsaren använder själv F5 och F9, så webben har knappar i stället:
- Plats, Spara, Ladda och Ladda ned (`.mnss`), samt uppladdning av ett
  tillstånd.
- *Håll för att spola tillbaka*.
- *Spela in*: vid stopp laddas `.mnr`-filen ned.
- Uppladdning av en `.mnr` spelar upp den.

Allt stannar i webbläsaren tills användaren laddar ned det.

### Tester

`test/session_state_test.cpp`:
- En plats återställer RAM och maskinhash. Tom plats och index utanför
  intervallet ger fel.
- En trasig uppladdning avvisas utan att något ändras.
- Rewind-djup och återgång till bild 240 och 120.
- Inspelning från satta knappar spelas upp i en annan session till identisk
  maskinhash. Live-input ignoreras under uppspelningen, och fel ROM-CRC avvisas.

`native_cli` spelar upp en inspelning från `matnes-check frames --record`
genom den riktiga native-loopen. Pages-rökskriptet testar platser,
nedladdningens bytes som uppladdning, en trasig uppladdning, rewind, samt
inspelning och uppspelning i WASM.

Återstår i ST3, utanför frontenderna: `matnes-check state save|load|info|diff`
och dumpar per minnesområde.
