# matnes

NES-emulator under utveckling. Se [TODO.md](TODO.md) för spelmålen och återstående arbete.

## Huvudlöst CPU-spår (NROM)

```sh
cmake -S . -B build/core -DMATNES_BUILD_GUI=OFF -DCMAKE_BUILD_TYPE=Debug
cmake --build build/core --parallel
ctest --test-dir build/core --output-on-failure
build/core/matnes-check trace --rom web/examples/ram-smoke.nes --max-cycles 8
```

Verktyget skriver CPU-cykel, PC/opkod och A/X/Y/P/SP före varje opkodhämtning.
Cykel 0 är första hämtningen efter resetvektorn; resetsekvensens busscykler är
ännu inte modellerade. Debuggläsningar använder en sidoeffektsfri `peek`; saknad
peek rapporteras som fel, inte som en vanlig I/O-läsning.

`--max-cycles` är obligatoriskt. `--instructions N` anger antal **slutförda**
instruktioner (standard 3). Exitkod 0 betyder att det begärda antalet hann köras,
inte att ett godtyckligt program är korrekt; cykelgräns, laddningsfel och CPU-fel
ger exitkod 1. Spåret är på stdout och sammanfattning/fel på stderr.

Exemplet börjar `$C123:A9`, `$C125:85`, `$C127:4C` på cykel 0, 2 och 5.
Med `--instructions 2 --max-cycles 5` är `$0010=$42` efter exakt fem cykler.
Kärnan kör fortfarande hela instruktionens effekter på dess första tick;
korrekt busscykeltiming och fler mappertyper återstår enligt arbetsplanen.
