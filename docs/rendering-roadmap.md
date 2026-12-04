# Roadmap: bild och bildrytm på desktop och webb

**Mål:** Samma C++-renderare på desktop och webb. CPU:n bygger bilden rad för rad, GPU:n visar färdiga bilder, och jämn bildrytm är standard. Det här är ett utkast; börja med steg 1 innan vi ändrar PPU:n.

## 1. Visa samma testbild på båda plattformarna

- [x] Lägg till en canvas i `web/index.html` och skapa WebGL 2-kontexten från C++. På desktop skapar SDL2 ett OpenGL ES 3-fönster. Kontext och presentation ligger utanför den gemensamma renderaren.
- [x] Visa ett statiskt testmönster (256 × 240, RGBA) med fyra olika hörnmarkeringar. Skapa en textur en gång, använd närmaste-granne-filtrering och behåll bildens proportioner när fönstret ändrar storlek. JavaScript sköter bara webbläsarkopplingen.
- [x] **Verifierat:** färger och skarpa pixelgränser i SDL/OpenGL ES (offscreen) och Chromium/WebGL 2. Exempel-ROM:en skriver fortfarande `$42` till RAM i Chromium, även om WebGL 2 saknas.

På Debian/Ubuntu använder desktopbygget `libsdl2-dev` och `libgles-dev`:

```sh
cmake -S . -B build/cmake
cmake --build build/cmake
./build/cmake/matnes
```

Det tidigare MatGui/PPU-demot finns som målet `matnes_ppu_demo` med `-DMATNES_BUILD_PPU_DEMO=ON`. Instruktioner för webben finns i [web/README.md](../web/README.md).

## 2. Rita rad för rad och publicera kompletta bilder

- [x] Rita det rullande testmönstret radvis i en CPU-arbetsbuffert. Varje ny bild flyttar mönstret exakt en pixel. Vid simulerad vblank byter buffertarna plats och den färdiga bilden får ett nytt bildnummer.
- [x] Uppdatera texturen med ett `glTexSubImage2D` per ny färdig bild som visas. Vid omritning av samma bild återanvänds texturen. Ingen överföring per rad och inga pixelkopior via JavaScript.
- [x] **Verifierat:** `mls-unit-test` täcker buffertbytet och förflyttningen. Ett SDL/OpenGL-test kontrollerade uppladdningsräknaren och att ofärdiga pixlar inte blir synliga. Mönstret rör sig i Chromium och exempel-ROM:en fungerar fortfarande.

Testmönstret använder tills vidare en enkel klocka på ungefär 60 bilder/s. Bildrytmen synkas till skärmen i nästa steg.

## 3. Mät och ställ in bildrytmen

- [ ] Lägg bildplaneringen i gemensam C++-kod. **Standard: bildtakten låses till skärmen, utan jitter** (ägarens beslut): en emulerad bild per skärmuppdatering eller per heltalsdelare. Vid 60 Hz visas en ny bild per uppdatering, även för PAL-spel, som då går cirka 20 % snabbare; vid 50/100 Hz går PAL i exakt fart; vid 120 Hz visas varje bild två gånger men laddas upp en gång. Ljudet resamplas efter den faktiska farten.
- [ ] Lägg till **exakt NES-hastighet** som val (originalfart med upprepade presentationer, lätt ryck) och som reservläge om skärmtakten inte är stabil. En fast 144 Hz-skärm kan till exempel inte visa ungefär 60 bilder/s med jämn heltalsrytm. Pausa vid behov i en dold flik och nollställ tidsreferensen vid återupptagning, så att emulatorn inte försöker spela ikapp hela pausen.
- [ ] Ändra bara förhållandet mellan emulerad tid och verklig tid, inte den interna CPU-/PPU-timingen. När ljud finns får ljudutmatningen följa fartjusteringen med omsampling.
- [ ] **Klart när:** automatiska tester med simulerade tidsstämplar verifierar jämn 60/120 Hz-rytm, reservläget och en sen callback. Kör sedan testmönstret på riktig hårdvara och mät tid mellan presentationscallbacks, upprepade bilder, överhoppade bildnummer och texturuppladdningar var för sig. På webben är callback-tiden ett mått på schemaläggning, inte ett bevis på när bilden faktiskt visades.

## 4. Koppla in PPU:n

- [ ] Låt PPU:n ersätta testmönstret som bildkälla. PPU:n skriver synliga pixlar efter sin egen timing och meddelar när en bild är färdig vid vblank. Behåll testmönstret som ett separat felsökningsläge.
- [ ] **Klart när:** en enkel grafiktest-ROM visar samma bild på desktop och webb, och renderaren inte behöver veta om pixlarna kommer från PPU:n eller testmönstret.
