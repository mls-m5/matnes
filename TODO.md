# TODO – matnes

**Mål:** Spela *Mr. Gimmick* (Skandinavien, PAL) och *Batman: Return of the Joker* (Europa, PAL) – bara de europeiska utgåvorna i respektive originalhastighet med bild, ljud och handkontroll på en Raspberry Pi Zero 2 W. Utvärdera ESP32-S3 när kärnan fungerar.

**Implementeringsplan för Sol:** Följ [spelroadmapen](docs/sunsoft-roadmap.md) från A1. Varje etapp beskriver implementation, testfall och godkännandekrav.

## 1. Kör ett CPU-test utan grafik

- [x] Lägg till ett regressionstest som kör `LDA #$42; STA $10` från RAM via `Cpu::tick()` och verifierar att `$0010` blir `$42`.
- [x] Rätta operandhämtningen i `src/cpu.cpp`, instruktionspekaren i `src/instruction-lookup.h` och opkod `$85` (`STA`, inte `STY`) i `src/instruction-mode.h`.
- [x] Lägg till ett bygg- och testmål för CPU-kärnan som inte kräver MatGui eller SDL.

## 2. Starta en minimal iNES-ROM

- [x] Rätta iNES 1.0-läsaren: läs hela 16-byte-headern, validera storlekarna och läs PRG- och CHR-data med rätt storleksenheter.
- [x] Koppla en mapper 0-kassett (NROM) till bussen. Rätta den 16-bitars programräknaren och läs resetvektorn från `$FFFC–$FFFD` i rätt byteordning.
- [x] Kör samma testprogram från en minimal ROM och kontrollera att den skriver `$42` till RAM efter reset.
- [ ] Lägg till en testkörare för [`nestest`](https://www.nesdev.org/wiki/Emulator_tests): starta vid `$C000`, jämför CPU-tillståndet före varje instruktion med referensloggen och skriv ut första avvikelsen.
- [ ] Lägg därefter till stöd för Blarggs [`instr_test-v5`](https://github.com/christopherpow/nes-test-roms/blob/master/instr_test-v5/readme.txt). Vänta tills ROM:en har initierat resultatfältet; läs sedan status på `$6000` och skriv ut diagnostexten från `$6004`. Använd en tidsgräns och returnera felkod vid underkänt test eller timeout.

## Verktyg: skriv egna ROM:ar

- [x] Få projektets assembler att generera korrekta 6502-bytes och bygg en komplett mapper 0-ROM från `.asm` med etiketter och resetvektor. Se [ASM1–ASM3 i spelroadmapen](docs/sunsoft-roadmap.md#verktygsspår-bygg-egna-nes-romar-med-projektets-assembler).
- [ ] Bygg ut assemblern (uttryck, konstanter, include/incbin, CHR-grafik) och skriv ett eget plattformsspel, [Rostbit](docs/game-design.md), som körs på emulatorn. Se ASM4, ASM5 och SPEL1–SPEL3 i spelroadmapen.
- [ ] Felsökning: debugutskrifter till terminalen, symbolfil, brytpunkter och minnesdump huvudlöst (DBG1), sedan en felsökningsvy med minne, PPU och mapper i native och webb (DBG2).
- [ ] Spara och ladda hela maskinens tillstånd, spela in och spela upp input per bild, minnesdumpar, snabbspar, spola tillbaka och RAM-sökning (ST1–ST3).
- [ ] Egna små test-ROM:ar per funktion (TROM) och en förladdad demo i webbversionen (WEBBDEMO).

## 3. Få bild, kontroller och grundljud

- [ ] Koppla ihop CPU och PPU med NTSC-timing. Implementera PPU-register, bakgrunder, sprites, OAM-DMA och vblank/NMI. Verifiera med en enkel grafiktest-ROM innan speltesterna.
- [ ] Lägg till handkontroll och ljud från NES:ens vanliga APU. Håll kärnan oberoende av fönster, skärm och ljudutgång.

## 4. Spela Batman och Gimmick!

- [ ] Implementera [mapper 69 (Sunsoft FME-7)](https://www.nesdev.org/wiki/Sunsoft_FME-7): PRG/CHR-bankväxling, styrbar nametable-spegling och IRQ-räknare baserad på CPU-cykler. Testa bankväxling och IRQ separat.
- [ ] Gör första banan i *Batman: Return of the Joker* (Europa) spelbar med korrekt bild, ljud och handkontroll. Använd en etablerad emulator som jämförelse vid avvikelser.
- [ ] Implementera PAL-klockning för CPU/PPU/APU. Verifiera *Mr. Gimmick* mot den skandinaviska utgåvan med korrekt bild, ljud och spelfart (cirka 50 Hz); inget expansionsljud krävs.
- [ ] För båda spelen: genomför slutspels-, replay- och prestandagrindarna G/H i spelroadmapen.
- [ ] Valfritt därefter: lägg till [Sunsoft 5B-expansionsljud](https://www.nesdev.org/wiki/Sunsoft_5B_audio) för japanska *Gimmick!* (NTSC).

## Bildpresentation på desktop och webb

Se [roadmap för bild och bildrytm](docs/rendering-roadmap.md) för ordningsföljd och hur varje steg verifieras.

- [ ] Använd en gemensam OpenGL-renderare i C++ (WebGL 2 via Emscripten). Testa med ett rullande mönster som ritas rad för rad i en arbetsbuffert. Byt buffert vid emulerad vblank och visa bara kompletta bilder.
- [ ] Standard: ingen jitter. De europeiska spelen körs i 60 Hz på en NTSC-maskin (som de amerikanska versionerna) med presentationen låst till skärmen; PAL 50 Hz finns som val. Behåll antal CPU-/PPU-cykler per emulerad bild och anpassa ljudutmatningen med omsampling.
- [ ] Erbjud exakt NES-hastighet som alternativ. Om skärmens frekvens inte passar inom den tillåtna fartjusteringen, behåll NES-hastigheten i stället för att ändra spelfarten markant. Mät presentationsintervall och tappade bilder på både desktop och webb.

## Webbversion

- [x] Bygg en statisk WebAssembly-demo med en medföljande test-ROM och lokal filväljare. Håll ROM-tolkning och emulering i C++; använd JavaScript bara för webbläsargränssnittet.
- [ ] När kärnan kan visa bild och spela ljud: koppla webbens rendering, ljud och handkontroller till samma C++-kärna.

## 5. Mät på Pi och utvärdera ESP32-S3

Se PI1–PI4 i [spelroadmapen](docs/sunsoft-roadmap.md): aarch64-bygge, GLES 2.0 för Pi Zero 2 W, prestanda och Pi som spelkonsol.

- [ ] Mät emuleringstid och bildöverföring var för sig på Pi Zero 2 W. Sikta på stabil PAL- respektive NTSC-hastighet (cirka 20,0 respektive 16,6 ms per bildruta) utan avbrott i ljudet. Mät även emulerade bildrutor per sekund utan bildutmatning eller fartbegränsning.
- [ ] Återanvänd bildbuffert och textur i Pi-versionen i stället för att skapa dem vid varje omritning. Optimera sedan utifrån mätningarna.
- [ ] Prova en separat ESP32-S3-frontend. Mät RAM, skärmens bandbredd och ljud på det faktiska kortet. Utvärdera RGB565 och radbuffertar om en hel bildbuffert tar för mycket RAM.
