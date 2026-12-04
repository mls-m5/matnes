# A3: ALU, adresser och stack

Referenser: [Obelisk 6502](https://www.nesdev.org/obelisk-6502-guide/reference.html),
[NESdev status flags](https://www.nesdev.org/wiki/Status_flags) och
[CPU addressing modes](https://www.nesdev.org/wiki/CPU_addressing_modes)
(kontrollerade 2026-12-03). NES/2A03 kör binär ADC/SBC även när D är satt.

## Ändringar

- ADC/SBC använder gemensamma `constexpr`-regler med ett brett mellanresultat;
  carry beräknas före avsmalning och overflow från ursprungliga operander.
  SBC subtraherar `operand + (1-C)`. CMP/CPX/CPY sätter C för `register >= operand`.
- BIT:s Z kommer från `A & operand`; N/V från operandens bit 7/6. LSR:s carry
  kommer från bit 0 (inte OR med ett). DEC/DEX/DEY och PLA uppdaterar N/Z.
  Shift/rotate och inkrement/dekrement gör avsiktlig byte-wrap uttrycklig.
- Relativa operander tolkas som tvåkomplement från PC **efter** instruktionen;
  branch läser inte målminnet som operand. Grund/tagen/sidbyte ger 2/3/4 cykler.
- Zero-page-indexering och båda zero-page-pekarebytes wrappar vid `$FF`.
  `(zp),Y` lägger faktiskt till Y. Indirekta mål behåller alla 16 adressbitar.
  JMP `($12FF)` hämtar hög byte på `$1200`, och sätter det faktiska hoppmålet.
- Indexerade läsningar lägger till den deklarerade sidkostnaden dynamiskt;
  stores/RMW behåller sina fasta totalkostnader. Adress/PC-wrap vid `$FFFF` är
  uttrycklig även för operandhämtning och relativa hopp.
- SP är åtta bitar: push skriver `$0100|S` före dekrement, pull ökar före läsning.
  16-bitars push är hög/låg och pull låg/hög. JSR/RTS och BRK/RTI har korrekta
  returadresser. PHP/BRK pushar B=1 och bit 5=1 utan att ändra ett levande B.
  PLP/RTI ignorerar dessa två stackbitar; debuggerrepresentationen är B=0, bit 5=1.

Äldre tester som förväntade omvänd SBC-borrow eller återläsning av bit 5=0
har rättats, inte tagits bort.

## Tester

`test/cpu_semantics_test.cpp` använder `mls-unit-test` och handskrivna bytes,
inte assemblern. Samma hjälpfunktioner som CPU:n använder har `static_assert`
för ALU-gränser, tvåkomplement, wrap och stack. Körtidsoraklet kontrollerar
alla 256×256×2 indata för **både** ADC och SBC med heltalsaritmetik och signed
intervallkontroll (131072 kombinationer per operation).

16 testfall täcker dessutom verkliga tick-program för ALU-flaggor med D=1,
alla jämförelseregister, BIT, shifts/rotates, N/Z på inkrement/dekrement,
zero-page-read/write-wrap, indirekta pekare, sidkostnad mot fast store/RMW-kostnad,
indirekt JMP, samtliga åtta branchvillkor, 16-bitars fetch/adress-wrap,
stackwrap, PHP/PLP, JSR→RTS och BRK→RTI med kontrollerade vektorer och faktiska
stackbytes. Alla tick-körningar är begränsade. A1:s `$42`-spår är oförändrat.

### Verifierat i miljön

- C++20, huvudlös GCC 12.2 Debug/strikt: CTest **9/9**.
- C++20, native-Clang från `/pis/tools/emsdk/upstream/bin/clang++`, samma
  strikta flaggor: CTest **9/9**.
- Flaggor: `-Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow`.
  Ingen varning i ändrad CPU-kod eller nya testets egna uttryck. Äldre
  tabell-/testvarningar finns kvar. Clang rapporterar även testbibliotekets
  `TEST_CASE`-makro som fångar oanvänt `this`; ingen global undertryckning införs.
  `clang-tidy` saknas.
- Emscripten CMake-bygge av hela webbfrontend och kärna lyckas. De åtta rena
  C++-testsviterna körda som WASM i Node: **8/8 sviter godkända**, inklusive
  A1/A2, alla A3-tester och ScreenFrames. Detta är inte ett browsertest.

WASM-testkommandot (från projektroten, med emsdk i PATH):

```sh
emcmake cmake -S . -B build/wasm -DMATNES_BUILD_GUI=OFF \
  -DBUILD_TESTING=OFF -DCMAKE_BUILD_TYPE=Debug
cmake --build build/wasm --parallel
em++ -std=c++20 -fexceptions -sENVIRONMENT=node -sEXIT_RUNTIME=1 \
  -sSTACK_SIZE=4194304 -Isrc \
  -DMATNES_EXAMPLE_ROM='"web/examples/ram-smoke.nes"' \
  --embed-file web/examples/ram-smoke.nes \
  test/cpu_semantics_test.cpp test/opcode_test.cpp test/instruction_test.cpp \
  test/cpu_tick_test.cpp test/cpu_register_test.cpp test/screen_frames_test.cpp \
  test/trace_test.cpp test/nrom_test.cpp test/mls-unit-test/test_main.cpp \
  src/cpu.cpp src/machine.cpp src/cartridge.cpp src/loadnes.cpp src/screen_frames.cpp \
  -o build/wasm/core-tests.cjs
node build/wasm/core-tests.cjs
```

Teststacken är större eftersom befintliga ScreenFrames-tester placerar stora
bildbuffertar på stacken; endast det licensierade egna RAM-exemplet bäddas in.
Emscripten varnar för befintligt saknat slut-return i
`instruction-lookup.h::getInstructionEnum(const char*)`; funktionen används
inte av dessa tick-tester och ändras inte här.

## Historisk avgränsning vid A3

Följande beskrev läget vid A3. Detta arbete är nu utfört i
[A4:s buss- och avbrottsmodell](cpu-bus-cycles.md).

Korrekt **totalt** cykelantal bevisar inte busscykelplacering. CPU:n utför
fortfarande instruktionens effekter på första tick och räknar sedan ned.
Adressfunktioner för stores/RMW kan fortfarande läsa I/O i onödan; dummy reads,
RMW:s två skrivningar, resetsekvens, IRQ/NMI-sampling och avbrottscykler återstår.
Ingen hårdvaru-IRQ/NMI eller DMA har lagts till i A3.
