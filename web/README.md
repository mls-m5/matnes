# Webbdemo

## Bygg webbdemon

Aktivera Emscripten (`source /pis/tools/emsdk/emsdk_env.sh` om SDK:n ligger där) och kör från projektroten:

```sh
emcmake cmake -S . -B build/wasm -DCMAKE_BUILD_TYPE=Release
cmake --build build/wasm
python3 -m http.server 8000 --bind 127.0.0.1 --directory build/wasm/site
```

Öppna <http://127.0.0.1:8000/>. Canvasen visar ett rullande testmönster med samma C++-renderare som på desktop. Den behöver WebGL 2, men ROM-testet kan köras även utan WebGL.

Klicka på **Kör exempel-ROM**. Ett godkänt test visar `RAM[$0010] = $42`. Du kan också öppna en egen `.nes`-fil och stega eller starta och pausa CPU:n. Filen läses lokalt och skickas inte till någon server.

Publicera hela innehållet i `build/wasm/site/` på en statisk webbserver, med filstrukturen intakt. Servera `.wasm` som `application/wasm`. Ingen backend behövs.

### GitHub Pages

Välj **Settings → Pages → Build and deployment → Source → GitHub Actions** i GitHub-repot. [Arbetsflödet](../.github/workflows/pages.yml) bygger och testar webbdemon och publicerar den automatiskt vid push till `master`. Det går också att starta manuellt från fliken **Actions** med `master` vald.

### Om ROM-filer och ansvarsfördelning

- Webbdemon kör CPU-kod från iNES 1.0 med mapper 0 (NROM). Det är ett diagnostikläge, inte en spelbar emulator: CPU-stödet är ofullständigt och webben saknar PPU, ljud och handkontroller.
- Det medföljande exemplet, `web/examples/ram-smoke.nes`, är skrivet för projektets regressionstest. Det har 16 KiB PRG-ROM, ingen CHR-ROM och startar vid `$C123`: `LDA #$42`, `STA $10`, följt av en loop på `$C127`.
- Lägg bara exempel du har rätt att distribuera i `web/examples/`. Lägg sedan till filen i webbbyggets `foreach(asset ...)` i `CMakeLists.txt` och ge den en länk eller knapp på sidan. Kommersiella spel följer inte med.
- ROM-tolkning, mapper och CPU körs i C++/WebAssembly. `web/app.js` är bara kopplingen till webbläsaren: filväljare, knappar, schemaläggning och visning av resultat. Lägg ny emuleringslogik i C++ så att den kan återanvändas på andra plattformar.

## Kör testerna utan grafik

```sh
cmake -S . -B build/test -DMATNES_BUILD_GUI=OFF
cmake --build build/test
ctest --test-dir build/test --output-on-failure
```
