# Huvudlöst CPU-spår (NROM)

```sh
cmake -S . -B build/core -DMATNES_BUILD_GUI=OFF -DCMAKE_BUILD_TYPE=Debug
cmake --build build/core --parallel
ctest --test-dir build/core --output-on-failure
build/core/matnes-check trace --rom web/examples/ram-smoke.nes --max-cycles 8
```

Verktyget skriver CPU-cykel, PC/opkod och A/X/Y/P/SP före varje opkodhämtning.
Från A4 omfattar tidsstämpeln även resetsekvensens sju busscykler:
första opkodhämtningen efter kallstart har cykel **7**, inte 0.
Debuggläsningar använder en sidoeffektsfri `peek`; saknad
peek rapporteras som fel, inte som en vanlig I/O-läsning.

`--max-cycles` är obligatoriskt och räknar programcykler **efter** kallstartens
sju resetcykler. Sammanfattningen anger samma programcykler, medan spårets
`CYC` är den absoluta CPU-klockan. `--instructions N` anger antal **slutförda**
instruktioner (standard 3). Exitkod 0 betyder att det begärda antalet hann köras,
inte att ett godtyckligt program är korrekt; cykelgräns, laddningsfel och CPU-fel
ger exitkod 1. Spåret är på stdout och sammanfattning/fel på stderr.

Exemplet börjar `$C123:A9`, `$C125:85`, `$C127:4C` på absolut cykel 7, 9 och 12
(programcykel 0, 2 och 5). Med `--instructions 2 --max-cycles 5` är `$0010=$42`
efter exakt fem programcykler, absolut cykel 12. Både spåret och budgetgränsen
har regressionstester för denna explicita reset-offset.

CPU:n utför nu en fysisk bussåtkomst per tick, med separata operand-, dummy-,
läs- och skrivcykler. Se [A4:s buss- och avbrottsmodell](cpu-bus-cycles.md).
PPU/APU och fler mappertyper återstår enligt arbetsplanen.

A5 lägger till `trace --reference PATH --test-mode nestest` och subkommandot
`blargg`. Se [referensgrindens protokoll och körresultat](cpu-reference-checks.md).
