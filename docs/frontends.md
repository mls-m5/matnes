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

- WEBBDEMO program menu: the page loads WASM and starts **Rostbit** at once.
  A row of buttons (`#program-list`) chooses between Rostbit and the TROM
  programs (controller, palette, background, scroll, sprites, sprite0, apu,
  latency, pal-ntsc), each with a one-line description. CMake embeds the
  sources of `examples/game`, `examples/lib` and `examples/tests` in the WASM
  file system (`--embed-file`, Python tools excluded), and
  `matnes_build_program(i)` assembles them with the same assembler and
  PNG-to-CHR code as `matnes-asm`/`matnes-png2chr` (Rostbit is byte-identical
  to the native build). No host tool is needed in the Emscripten build and no
  ROM file is published. The page then starts the bytes like an opened ROM, so
  the per-game picture rate, sprite limit, recordings and savestates work.
  API: `matnes_program_count()`, `matnes_program_name(i)`,
  `matnes_program_about(i)`, `matnes_build_program(i)` (address of the iNES
  bytes, 0 on error) and `matnes_program_size()`. TROM fme7 is not in the menu
  because mapper 69 needs an explicit board profile. The older
  `matnes_load_demo` (controller from `web_demo_rom.h`) stays for the replay
  API and the tests.
  `tools/web-smoke.cjs` builds and runs every program and replays
  `test/rostbit-level1.mnr` in WASM to the won boss fight (score 007630).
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

## F: jämn bildrytm, mätning och val per spel

**Planerare:** `FramePacer` i `EmulatorSession` är den gemensamma C++-planeraren
för native och webb. Den ändrar bara förhållandet mellan emulerad och verklig
tid, aldrig antal CPU-/PPU-cykler eller mapper-IRQ per bild. Ljudet följer
den faktiska farten via E4:s hastighetsföljare (±0,5 %).

**Lägen** (`RegionMode`):

| Läge | Maskin | Bildtakt |
|---|---|---|
| `auto` (standard) | enligt kortprofilens presentationshint | |
| `60hz` | NTSC | 60,10 bilder/s, en per uppdatering på 60 Hz (±0,5 %) |
| `pal-locked` | PAL | **en PAL-bild per skärmuppdatering** vid 50/60 Hz och varannan vid 100/120 Hz. Inget ryck; på 60 Hz går spelet cirka 20 % snabbare |
| `pal` | PAL | exakt 50,007 bilder/s (original). På 60 Hz upprepas var femte presentation |
| `profile` | kortprofilens region | egen takt |

Standarden kommer från en **presentationshint i kortprofilen** (B5), inte
från spelspecifik emuleringskod:
- Batman (Europa) → `60hz`, eftersom HUD:en är sprites.
- Mr. Gimmick (Skandinavien) → `pal-locked`, eftersom FME-7-IRQ:n för
  statusraden är räknad i PAL-cykler: delningen hamnar på rad 190 i PAL men på
  rad 224 på en NTSC-maskin (agent3:s D3-pass).
- Okända PAL-dumpar → `pal-locked`, som alltid är säkert.
- NTSC-dumpar → `60hz`.

I `pal-locked` mäter `FramePacer` skärmens uppdateringsintervall (första
mätningen direkt, sedan glidande medel; pauser ignoreras) och kör en bild per
uppdatering upp till cirka 75 Hz, annars en bild varannan. Ljudgeneratorn får
fartfaktorn (`setSpeed`, t.ex. 60/50,007 ≈ 1,2), så att PCM resamplas till
realtid: 3 s ger 144 000 samples vid 48 kHz, inte 172 800.

Läget byts med `M` i native (60 Hz → PAL låst → exakt PAL) och med väljaren
på webben. Bytet startar om spelet, eftersom regionen ingår i varje
tillstånd, och valet **sparas per spel** (PRG+CHR-CRC):
- native: `region-choices.txt` i `$MATNES_CONFIG_DIR`,
  `$XDG_CONFIG_HOME/matnes` eller `~/.config/matnes`. `--region` sparar och en
  senare start utan flagga använder valet.
- webb: `localStorage`.

**Visning:**
- native: fönstertiteln visar maskinens region och läge, uppmätt skärmfrekvens
  (glidande medel av swap-intervallen) och fartfaktor (nya bilder per sekund ÷
  maskinens bildfrekvens).
- webb: statusraden visar samma uppgifter plus emuleringstid.

**Mätning (native):** separata `StageTiming` för emulering (`advance`), ritning
med eventuell texturuppladdning, och swap. Medel, p95 och max skrivs ut vid
avslut, liksom presentationsloggen (presentationer, nya bilder, upprepningar
och överhoppade bilder). Med blockerande vsync går presentation och väntan
inte att skilja åt i swap-tiden. En browser-callback är inte bevis på fysisk
scanout. `ScreenFrames` har kvar två buffertar och renderaren en textur, som
bara laddas upp för en ny bild.

**Tester** (`test/presentation_test.cpp`, injicerade tidsstämplar genom den
riktiga sessionen och maskinen):

| Läge | Skärm | Resultat |
|---|---|---|
| 60 Hz | 60 Hz | 600 presentationer = 600 nya bilder, 0 upprepade, 0 överhoppade |
| 60 Hz | 120 / 144 Hz | 600–602 nya, presentationer ≈ 2× / 2,4×, 0 överhoppade, högst 1 bild per uppdatering |
| PAL | 50 Hz | 500 nya, 0 upprepade |
| PAL | 60 / 100 Hz | 499–501 nya, 0 överhoppade |
| 60 Hz | en callback 100 ms sen | högst 2 bilder i den uppdateringen, högst 1 överhoppad |
| 60 Hz | 30 s dold flik | ingen ikappkörning (högst 2 bilder i en uppdatering) |
| PAL låst | 60 Hz | 600 nya = 600 presentationer, 0 upprepade, 0 överhoppade |
| PAL låst | 50 / 100 / 120 Hz | en bild per uppdatering / varannan, 0 överhoppade |

Fallen med 120/144/100 Hz, sen callback och dold flik körs 2 s (Debug-byggen
är långsamma); 60 Hz, PAL vid 60 Hz och PAL låst vid 60 Hz körs hela 10 s.

`native_cli` kontrollerar att valet minns och att rapporten finns.
Återstår (G): kontrollera på en riktig skärm att europeiska spel i 60 Hz-läge
inte får felplacerade FME-7-delningar eller VRAM-skrivningar som spiller ut
i bild.

## UX: handkontroller, knappinställningar, helskärm, tema och spritegräns

All logik finns i frontendkoden. Kärnan, replays och golden-filer påverkas inte.

**Knappar** (`src/input_config.*`, plattformsneutral och testad):
- Spelare 1: W/A/S/D med piltangenterna som alternativ, K = A, J = B,
  Backsteg eller höger Shift = Select, Enter = Start.
- Spelare 2: numeriska tangentbordet (8/2/4/6, 3 = A, 1 = B, − = Select,
  Enter = Start).
- Ingen standardknapp krockar med snabbtangenterna (Esc, P, R, M, F, L, Tab,
  0–9, F1–F12), och `isReservedKey` hindrar att de binds.
- Native sparar i `input.txt` i konfigurationskatalogen, webben i
  `localStorage`.

**Handkontroller (native):**
- Alla joystickar öppnas vid hotplug, och de två första blir spelare 1 och 2.
- Kontroller i SDL:s databas får standardlayouten (nedre knappen = B, högra = A).
  Okända kontroller läses som rå `SDL_Joystick` med knapp-, hatt- och
  axelbindningar. Utan hatt styr den första spaken.
- Pausmenyn öppnas med Esc, Select+Start (alla kontroller) eller Guide.

**Webb:** Gamepad API för två spelare, med standardmappning eller egen layout.

**Pausmeny (native, `src/frontend_menu.*`):** ritas i 256×240 med den egna
pixelfonten över den dämpade spelbilden. Den innehåller:
- fortsätt, läge, sparplats, spara och ladda
- knappar för spelare 1 och 2 (tangentbord eller handkontroll, "tryck en
  knapp", återställ standard)
- helskärm, skalning, sprites, återställ spel och avsluta
- version och byggtyp

`matnes --menu-snapshot UT.ppm` skriver menyn som bild.

**Helskärm:** F eller Alt+Enter i native och på webben. Muspekaren göms.
Heltalsskalning med svarta kanter är standard, och "fyll" är ett val (sparas i
`display.txt` respektive `localStorage`).

**Webbtema:** mörk sida, paneler och knappar i retrostil, och typsnittet
`web/matnes-pixel.ttf`. Typsnittet är eget (CC0) och byggs av
`tools/make_pixel_font.py` från samma 5×7-glyfer som native, plus ÅÄÖ med
flera. Inga externa CDN används. Inställningspanelen har helskärm, skalning,
spritegräns och knapptabell.

**Spritegräns:** av som standard i frontenderna, så att alla sprites ritas utan
flimmer. Sprite-utvärderingen, overflow-flaggan med diagonalbuggen,
sprite-0-hit och all CPU-synlig timing är alltid som på hårdvaran: bara
ritningen ändras, och extra sprites läses via sidoeffektsfri `peekVram`.
Inställningen finns i pausmenyn, på webben, som `--sprite-limit on|off` och med
tangenten L. Den sparas per spel (`sprite-limits.txt` / `localStorage`).
Kärnan, testerna, TROM, kontrollpunkter och G-replays kör med gränsen på
(hårdvaruläge). `ppu_sprites_test` visar att alla 12 sprites på en rad syns med
gränsen av medan `$2002`-overflow och sprite-0-hit är oförändrade.

**Byggtyp och hastighetsvarning:** utan byggtyp blir bygget Release. `--version`
och menyn visar byggtypen. Om farten ligger under 0,98 i minst 2 s visas
"Emuleringen hinner inte med (Debug-bygge?) X ms per bild" överst i
spelbilden, i titeln, i pausmenyn och på stderr. På webben visas den i
statusraden.

**Inte provat:** native-fönstret och webbsidan med riktig skärm, tangentbord
och handkontroll, eftersom miljön saknar skärm och webbläsare. Webbtypsnittet
är kontrollerat strukturellt (checksummor, cmap, glyfer) men inte renderat i
en webbläsare.
