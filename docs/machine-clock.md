# B1: gemensam maskin, kassett och deterministisk klocka

## Ägande och ett exekveringsspår

`Machine` i `src/machine.*` äger en `Cpu`, en `Cartridge`, ett `IPpuClock` och
ett `IApuClock`. Kassetten i `src/cartridge.*` behåller **hela** `RomData`,
inklusive PRG, CHR och header, samt äger sin mapper. Mappern refererar kassettens
oflyttbara ROM-buffertar i stället för att kopiera banker. Maskinen och
kassetten är inte kopierbara/flyttbara; `unique_ptr` kan flytta deras ägande
utan att flytta objekten eller ogiltigförklara buss-/ROM-referenser.

`NromMachine` i `nrom.h` är nu en **typalias för samma Machine**, inte en andra
emulator eller en separat CPU-only-loop. Gamla diagnostikklienter kan fortsätta
använda namnet och `tick()`, vilket bara anropar `tickCpuCycle()`. A5-runnern,
`matnes-check` och webbens CPU-diagnostik använder den gemensamma maskinen.
Den gamla `nrom.cpp` är borttagen. `loadRom` och assemblerns verkliga CLI-boot
är bevarade. Desktop-renderartestet är fortsatt separat; spelbilder i
frontenderna hör till D1.

## Mapperkontrakt och NROM

`IMapper` erbjuder CPU read/write/side-effect-free peek, PPU-CHR read/write/peek,
CIRAM-sidval, `clockCpu()` och `irqPending()`. `Cartridge` delegerar dessa portar
till samma ägda mapper. **Mapper 69 är inte implementerad**: normal laddning
av ett sådant ROM ger fortfarande ett tydligt fel. En explicit injektions-
konstruktor finns för integration/testdubblar; den är inte mapperdetektion.

Mapper 0 fungerar med 16/32 KiB PRG och 8 KiB CHR-ROM eller separat nollfylld
8 KiB CHR-RAM. CHR-ROM är skrivskyddat. NROM16 speglas mellan `$8000` och
`$C000`; NROM32 har två distinkta halvor. Vektorer kan läsas före någon
mapper-skrivning/klockning. Den tidigare diagnostikprofilens 8 KiB PRG-RAM på
`$6000..7FFF` finns kvar och överlever varm reset, utan batteri-/fil-I/O.
Verkliga kortprofiler/RAM-konfigurationer hör till senare kassettarbete.

NROM:s horisontella/vertikala CIRAM-regel är `constexpr` och samma funktion
anropas av mappern och testas statiskt/körtid. Fyra-skärms-NROM och trainers
avvisas uttryckligt; de får inte tyst modelleras som ett vanligt 2 KiB-CIRAM-kort.
CHR utanför `$0000..1FFF` ägs inte av mapperns CHR-port. Ingen PPU-register-
eller nametable-/palettemulering impliceras av dessa portar.

## NTSC-cykelordning

Ett anrop till `tickCpuCycle()` gör, i denna ordning:

1. En CPU-busscykel via det befintliga mikrosteget. Vid en scheduler-hold
   avancerar CPU:ns **förflutna** cykelräknare, men inte instruktion eller buss.
2. En `Cartridge::clockCpu()` till den ägda mappern.
3. En `IApuClock::clockCpu()`.
4. Tre `IPpuClock::clockDot(cartridge)` – fast **NTSC 3:1** i B1.
5. PPU:s logiskt aktiva NMI-nivå skickas till CPU:n **efter varje dot**,
   inte bara efter den tredje. Därmed försvinner inte en kort aktiv/inaktiv
   puls inom samma CPU-cykel. Mapper- och APU-IRQ OR-kombineras som nivåer efter
   periferifasen och är tillgängliga för nästa CPU-ticks pollning.

CPU-bussen kommer alltså före denna cykels mapper/APU/PPU-klockning.
Buss-/registereffekter är synliga för dessa efterföljande periferisteg.
A4:s CPU samplar de föregående cykelns insignalnivåer i början av sitt tick;
periferifasens nya signaler kan inte retroaktivt ändra samma ticks pollning.
NMI förblir flanklatchad och IRQ accepterad enligt A4:s instruktionsgränser.
Fortsatta PPU/APU/DMA-timingtester får styra framtida finkorrigeringar av
maskinordningen, inte frontendens callback eller väggklockan.

`MachineClocks` räknar verkliga scheduler-anrop till CPU/mapper/APU/PPU.
Det finns ingen väggklocka, GL- eller ljudenhet i denna kärna. Vid vanliga
körningar matchar CPU:ns absoluta cykeltal maskinens `cpuCycles`, även under
hold. A5:s **explicita testinitialisering** kan rebasa CPU-spårets tidsstämpel
från första referensraden; den skriver inte om periferiernas verkliga
klockhistorik. Budgetdifferenserna i referensrunnern förblir oförändrade.

## Kallstart, reset och stall

Maskinens konstruktor ansluter kassetten, anropar `Cpu::beginColdStart()` och
kör sedan **sju ordinarie `tickCpuCycle()`**. Inte ens reset får hoppa över
mapper/APU/PPU-klockningen. Efter konstruktion:

```text
CPU-cykler = 7, mapper-klockor = 7, APU-klockor = 7, PPU-dots = 21
SP = FD, PC från FFFC/FFFD, första instruktionsspår har CYC = 7
```

`Cpu::start()` finns kvar för rena CPU-komponenttester och använder samma
resetmikrosteg; `Machine` använder inte en intern sjucykelloop som skulle
kringgå dess periferier. Varm `requestReset()` nollställer inte maskintid eller
kassett-RAM. Endast CPU-resetsekvensen är här implementerad; verkliga
PPU/APU-resetregister finns inte ännu.

`stallCpuCycles(n)` adderar en kontrollerad scheduler-hold. Överflöde är ett
fel. Under hold fortsätter mapper/APU/PPU och signalerna, och CPU:ns elapsed
cycle ökar, medan PC, register och partiellt instruktionssteg hålls kvar.
Detta är **inte RDY, OAM-DMA eller DMC-DMA**: inga DMA-överföringar eller
stallrelaterade dummy-bussläsningar hittas på. Denna testbara seam ersätts/
kopplas till den riktiga DMA-arbitreringen i C3/E2.

1000 extra CPU-cykler efter kallstart ger alltså totalsiffrorna **1007 / 1007 /
1007 / 3021**; skillnaden är exakt **1000 / 1000 / 1000 / 3000**. Samma differens
bevisas med 1000 hold-cykler mitt i LDA, utan någon extra CPU-bussåtkomst.

## Vad som uttryckligen bara är testdubblar

Standardperiferierna heter `PpuClockCounter` och `ApuClockCounter`. De räknar
anrop men emulerar **inte** raster, vblank, paletter, ljud eller register.
De genererar ingen NMI/IRQ, framebuffer eller färdig frame. Gamla
`ppu.h`-/`apu.h`-prototyper används inte som en låtsad spelmaskin.

`runUntilFrame(maxCycles)` kör samma scheduler tills PPU-portens publicerade
`frameNumber()` ändras; det returnerar `false` vid budgetgränsen. Nollbudget
avancerar ingenting. Med standardräknaren returneras alltid `false`, aldrig en
påhittad frame efter ett beräknat antal cykler. Testsviten injicerar namngivna
testdubblar som publicerar ett känt frame-/NMI-/IRQ-event för att bevisa
kontraktet och ordningen, även när CPU hålls.

Kvar i följande rutor:

- **B2:** riktning/adressägare på CPU-bussen, PPU/APU/controller-register,
  registeralias och verklig öppen buss. I dag äger Bus fortfarande intern RAM
  och kassetten sina tidigare CPU-adresser; PPU/APU-räknarna får inga I/O-anrop.
- **B3/B4:** riktiga mapper 69-banker och FME-7-IRQ, inte testdubbelns flagga.
- **B6:** TimingProfile, PAL-masterdelare och fraktionell PPU-fas. Ingen
  PAL-emulering eller FPS-faktor införs genom denna fasta NTSC 3:1-loop.
- **C:** riktiga PPU-register/minne, raster, publicerade spelbilder och OAM-DMA.
- **E:** riktig APU, frame-/DMC-IRQ, samplehämtning, ljud och DMA-samspel.
- **D1:** webb/native som visar dessa riktiga frames i stället för diagnostik.

## Tester och verifierat resultat

`test/cartridge_test.cpp` har fem fall med oberoende bytes för PRG-/CHR-ägande,
NROM16/32, CHR-ROM/RAM, RAM-ändpunkter, CIRAM-regeln och uttryckliga fel.
`test/machine_test.cpp` har elva fall med injicerade, ägda testdubblar. De
kontrollerar verkliga anropsräknare (inte bara maskinens egna summor), kall/varm
reset, exakt `bus → mapper → APU → PPU×3`, 1000 aktiva och 1000 hållna cykler,
partiell instruktion, side-effect-free peek, kort NMI-puls mellan dots,
kombinerade mapper/APU-IRQ och bounded frame-kontraktet.

- Huvudlös Debug, strikt GCC 12.2 och strikt SDK-native-Clang: CTest **17/17**.
- Flaggor: `-Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow`.
  Inga nya produktionsvarningar. Äldre tabell/testvarningar och mls-makrots
  oanvända `this`-capture är kvar; `clang-tidy` saknas.
- A1-spåret och ASM3:s verkliga CLI-boot är kvar och gröna.
- A5 återkörd via **nya Machine**: riktiga nestest matchar fortfarande
  **5003** officiella rader + gränsraden före `$04`, **14572** programcykler.
  Alla **16 OFFICIAL_ONLY fristående NROM-deltester** i Blargg instr_test-v5
  passerar med exakt samma cykelantal som [A5-resultatet](cpu-reference-checks.md).
  Endast lokala ignorerade externa kopior används, ingen sådan data i Git/CI.
- Emscripten bygger hela webbfrontenden. Alla **15 C++-sviter** passerar som
  WASM i Node, inklusive machine/cartridge och boot av eget CLI-genererat ROM.
  Detta är inte browser-/PPU-/APU-/spelacceptans.

Aktuellt samlat WASM-testkommando efter native CTest genererat eget ROM:

```sh
emcmake cmake -S . -B build/wasm -DMATNES_BUILD_GUI=OFF \
  -DBUILD_TESTING=OFF -DCMAKE_BUILD_TYPE=Debug
cmake --build build/wasm --parallel
em++ -std=c++20 -fexceptions -sENVIRONMENT=node -sEXIT_RUNTIME=1 \
  -sSTACK_SIZE=4194304 -Isrc \
  -DMATNES_EXAMPLE_ROM='"web/examples/ram-smoke.nes"' \
  -DMATNES_GENERATED_ROM='"/assembled-smoke.nes"' \
  --embed-file web/examples/ram-smoke.nes \
  --embed-file build/core/asm-cli-fixture/ram-smoke.nes@/assembled-smoke.nes \
  test/machine_test.cpp test/cartridge_test.cpp test/assembler_rom_test.cpp \
  test/assembler_program_test.cpp test/assembler_test.cpp test/diagnostics_test.cpp \
  test/cpu_bus_test.cpp test/cpu_semantics_test.cpp test/opcode_test.cpp \
  test/instruction_test.cpp test/cpu_tick_test.cpp test/cpu_register_test.cpp \
  test/screen_frames_test.cpp test/trace_test.cpp test/nrom_test.cpp \
  test/mls-unit-test/test_main.cpp src/machine.cpp src/cartridge.cpp \
  src/assembler_rom.cpp src/assembler.cpp src/diagnostics.cpp src/cpu.cpp \
  src/loadnes.cpp src/screen_frames.cpp -o build/wasm/core-tests.cjs
node build/wasm/core-tests.cjs
```

B2 har inte påbörjats i denna leverans.
