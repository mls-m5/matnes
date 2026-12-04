# A5: oberoende CPU-referensgrind

## CLI och skydd mot falska PASS

```sh
matnes-check trace --rom LOCAL/nestest.nes --reference LOCAL/nestest.log \
  --test-mode nestest --max-cycles 100000
matnes-check blargg --rom LOCAL/01-basics.nes --max-cycles 100000000
```

Referensjämförelse kräver **explicit** `--test-mode nestest`; den kan inte
kombineras med ett mindre `--instructions`-antal. Vanlig ROM-laddning använder
fortfarande resetvektorn. Endast testläget sätter PC=`$C000` och initialiserar
A/X/Y/P/SP och den absoluta CPU-cykeln från referensens första rad. Opkoden
hämtas fortfarande från ROM via sidoeffektsfri peek och jämförs, aldrig från
referensen för exekvering.

Parsern läser standardloggens PC, första opkodbyte, A/X/Y/P/SP och decimal
`CYC`. PPU- och disassemblykolumner ignoreras. Varje instruktionsgräns jämförs;
första avvikande fältet, radnumret, förväntad/faktisk rad och senaste högst 16
instruktioner rapporteras. För officiell grind jämförs även gränsraden före
första inofficiella opkoden, men den opkoden körs inte. En referens som slutar
innan denna gräns är **ofullständig**, inte PASS. Detta hindrar en avklippt
logg eller ett litet instruktionsantal från att maskera resten av nestest.

Alla lägen kräver `--max-cycles`. Budgeten räknas efter initial kallstart eller
testinitialisering; varm reset räknas inom budgeten. TIMEOUT, parserfel,
CPU-fel och referensavvikelse ger exitkod 1, aldrig PASS. Exitkod 0 betyder att
den uttryckligt valda grinden passerade, inte att en hel NES är korrekt.

## Blarggs protokoll och testkort

Sedan B1 är `NromMachine` en källkompatibel alias för den gemensamma
[`Machine`](machine-clock.md). Diagnostikkortet har mapper 0 och
8 KiB PRG-RAM på `$6000..7FFF`. Varken batterilagring, en full PPU/APU eller
andra mappertyper impliceras. PRG-RAM överlever varm reset.

Runnern använder endast peek och kräver först signaturen **DE B0 61** vid
`$6001..3`. Nollor från oansluten eller oinitierad buss är därför inte PASS.
Med giltig signatur betyder `$6000`:

- `$80`: kör vidare.
- `$81`: kör vidare i minst 178978 NTSC-CPU-cykler (minst 100 ms), begär sedan
  riktig sjucykel-reset via CPU:n. Upprepa inte samma begäran medan `$81`
  står kvar; en ny begäran kan komma efter annan status.
- `$00`: PASS.
- `$01..7F`: testfel; övriga statuskoder är också fel, inte PASS.

Diagnostext från `$6004` läses till nollterminator, högst 4096 byte, med tydlig
trunkeringsmarkering vid gränsen. Vid fel/timeout följer även senaste
instruktionerna. Resetfördröjningen följer maskinens region: 178978 cykler för NTSC och
166261 för PAL (`--region pal`), alltså minst 100 ms. Protokollreferens: [instr_test-v5 readme](https://github.com/christopherpow/nes-test-roms/blob/95d8f621ae55cee0d09b91519a8989ae0e64753b/instr_test-v5/readme.txt).

## Externa körningar, 2026-12-03

Källor: `christopherpow/nes-test-roms`, commit
`95d8f621ae55cee0d09b91519a8989ae0e64753b`.
Alla ROM:ar, loggar, uppströmskällor och byggda testartefakter ligger lokalt
under ignorerade `build/external/`, **inte i Git eller publik CI**.
Inga kommersiella spel eller extern referensdata bäddas in i projektets tester.

### Riktig nestest med separat referenslogg

`other/nestest.nes` jämförd mot `other/nestest.log`, inte mot egen assembler
eller egen genererad logg. Resultat:

- **5003 officiella instruktioner matchade och slutförda**.
- Även rad 5004:s startstatus matchade vid PC=`$C6BD`, opkod `$04`.
- Stopp före den inofficiella opkoden, absolut cykel **14579**, dvs **14572**
  programcykler efter första radens cykel 7. Maxbudget 100000.
- Ingen avvikelse eller CPU-specialfix behövdes.

SHA-256:

```text
nestest.nes f67d55fd6b3cf0bad1cc85f1df0d739c65b53e79cecb7fea8f77ec0eadab0004
nestest.log 442c4dd5539c7e88b3fd73c7b732a7eadbd22b47c2cd9e58397ef147f64f6f8f
```

### Blargg instr_test-v5, fristående officiella NROM-tester

Samtliga **16** nedan byggdes från oförändrade uppströmskällor med
`OFFICIAL_ONLY`, ett fristående ROM per källfil. Alla headers verifierades som
**mapper 0**, och alla gav giltig signatur, status `$00` och text `Passed`.
Ingen samlings-ROM med annan mapper användes.

ca65/ld65 från cc65-taggen **V2.19**, Git **5552824** (verktygen skriver själva
`V2.18 - Git 5552824`). Byggt från katalogen `instr_test-v5/source`:

```sh
ca65 --feature force_range -I common -D OFFICIAL_ONLY -o test.o 02-implied.s
ld65 -C nes.cfg test.o -o 02-implied.nes
```

`force_range` behövs för äldre uppströmslitteraler som `.word -1` och `adc #-1`;
det är assemblerns modulo-encoding, inte ändrade testförväntningar. Uppströms
CHR-alignments ger varningar om 512-byte-alignment. Inga checksummor eller
instruktionsassertioner ändrades. `OFFICIAL_ONLY` väljer bort deras uttryckliga
inofficiella sektioner. Bygginstruktionen repeterades för samtliga 16 källfiler.

Körda med GCC 12.2 Release, maxbudget **100000000 cykler per ROM** och dessutom
60 s yttre processtimeout. Alla avslutade normalt före båda gränserna.

| Test | OFFICIAL_ONLY programcykler | Med riktig PPU (C3) | Publicerad original-single, programcykler |
|---|---:|---:|---:|
| 01-basics | 324275 | 507689 | 330200 |
| 02-implied | 2086496 | 2291041 | ej körd |
| 03-immediate | 1202607 | 1397618 | ej körd |
| 04-zero_page | 2182822 | 2350603 | ej körd |
| 05-zp_xy | 4297282 | 4494813 | ej körd |
| 06-absolute | 2193872 | 2380385 | ej körd |
| 07-abs_xy | 5740130 | 5894499 | ej körd |
| 08-ind_x | 2127523 | 2291041 | ej körd |
| 09-ind_y | 2124064 | 2291040 | ej körd |
| 10-branches | 1026610 | 1218940 | 1033403 |
| 11-stack | 4677515 | 4852177 | 4682775 |
| 12-jmp_jsr | 316410 | 474419 | 322670 |
| 13-rts | 219057 | 385081 | 223119 |
| 14-rti | 220956 | 385076 | 225084 |
| 15-brk | 536423 | 742445 | 540320 |
| 16-special | 151533 | 358782 | 157793 |

Kolumnen *Med riktig PPU* gäller sedan C2/C3, när `matnes-check` och
`Machine(rom)` använder `NesPpu` med vblank. Testskalet väntar på vblank efter
reset, och den väntan tog ingen tid mot den tidigare räknardubbeln. Med C3:s
vblank-undertryckning (en `$2002`-läsning precis före 241:1) väntar
synkloopen ibland en bild till, som på hårdvara. Alla 16 passerar fortfarande;
skillnaden mot kolumn 1 är 165–184 tusen cykler.
nestest påverkas inte (5003 rader, 14572 cykler).

De åtta angivna publicerade original-single-ROM:arna kördes också separat och
passerade. Originalen 02–09 blandar officiella och inofficiella instruktioner;
OFFICIAL_ONLY-byggena ovan är acceptansen för deras officiella delar. Egna
singles skriver inget filnamn i diagnostexten, vilket uppströms build-readme
förklarar; de skriver fortfarande `Passed` och status 0. Ingen CPU-avvikelse
eller blockerare återstår för **dessa** officiella körningar. Inofficiella
deltester, `all_instrs` och samlings-ROM:en `official_only.nes` är inte passerade
eller körda här.

SHA-256 för lokalt byggda OFFICIAL_ONLY-singlar, i tabellens ordning:

```text
01-basics    fe4bc25b6f0073d62d736cf8136cb253e016a5dbda66bcc14e2debae5feccdc1
02-implied   16884a059f5fbfcb7125188fbe088aa680c4c1465561e45ec729fee22ca5cf29
03-immediate 953238b553b8f6e505c07e77607e364ed41389e7ffaaec7111060e0729e591e6
04-zero_page 50bc4290f42f153aeb87d953d331ef0e6ddf8a40a2f5905bf8b66aed05ecf6f2
05-zp_xy     352c22e7a58d38f959b8fb8aa8ae486ec5e38d178bd5155e586b3b1c95101dde
06-absolute  4d86a3b27e408a6b5384aeb90ac3b8c701ab6cf4cb7771f9fa5ec9f775e46d28
07-abs_xy    53bbc8501d989f0fce2040c83084d8331c3f07a5744aafde9082638946496020
08-ind_x     b8f4c7af13cef460753d0e5b87ce1634889480cf7dcc57c8970e0fc12b2b2ff8
09-ind_y     a6b9572baaa5560bd4df7eb43e27a0ba756e177cd3f174556b8e46d30d89c1b0
10-branches  44e9997048bcfeea0578f30dbb5dabae741a29175e14b6037947a608555d53d9
11-stack     8dae56a332dc1f13d8f2834a9b425c8f2c5db35fb4872520053328e18c3f396f
12-jmp_jsr   c06c048be705334a42a109e61c8a46078228fb92ad68380d253304ec7e8e00ad
13-rts       d2be38fa1eb010525b4811c638de071f4eb6e31777858ed26d0c70dd6305b3a8
14-rti       f9fcab39b535da6edbaee06e5aae9ea093b6d112dca1a7355690b9417a211b3f
15-brk       17dbdf476af616d536b74e0490964c2aa9904cbbb4b8241e6d35b728cc9a54bf
16-special   8426e06ad5f4d82a706fc654e77ab61ae265b35ab36c9843e632a63106306307
```

## Regression utan extern data

`test/diagnostics_test.cpp` använder handskrivna bytes och separat handskriven
referens, inte projektets assembler. Testerna täcker varje jämfört fält,
explicit startläge och första register/cykel, trasig/ofullständig logg,
officiell prefixgräns, timeout mitt i store, historikgräns, PRG-RAM:s ändpunkter,
signatur/status, felkoder, CPU-fel, lång text, minst 100 ms resetfördröjning,
verklig varm reset med bevarad RAM samt kvarstående `$81` utan resetstorm.
Protokollets rena tillståndsregler testas med `constexpr/static_assert`.
CLI-tester kräver rätt optionskombinationer och avvisar noll utan signatur.

Native CTest: **11/11** i Debug, strikt GCC och strikt SDK-native-Clang.
Flaggor: `-Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow`.
Inga varningar i ny/ändrad produktionskod; kända äldre tabell/testvarningar
och testmakrots oanvända `this`-capture finns kvar. `clang-tidy` saknas.

Emscripten bygger hela webbfrontenden. De **10 C++-sviterna** körs gröna som
WASM i Node; endast vårt egna bundlade RAM-exempel bäddas in. Utöka kommandot
i [A3](cpu-semantics.md) med `test/cpu_bus_test.cpp`,
`test/diagnostics_test.cpp` och `src/diagnostics.cpp`. Externa referens-ROM:ar
är bara körda native här, inte publicerade eller bundlade i WASM.

ASM-stegen eller B1 har inte påbörjats. Denna grind bevisar officiell CPU-funktion
för de listade testen, inte PPU/APU, DMA eller spelacceptans.
