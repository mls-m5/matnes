# Assembler – ASM1 till ASM5

Assemblern ingår i `matnes_core` och i det huvudlösa CMake/CTest-bygget.
ASM1:s instruktioner kompletteras av ASM2:s tvåpassflöde för etiketter,
kommentarer och datadirektiv samt ASM3:s fasta NROM-profil och filverktyg.

## Bygg ett eget NROM-exempel

```sh
cmake -S . -B build/core -DMATNES_BUILD_GUI=OFF -DCMAKE_BUILD_TYPE=Debug
cmake --build build/core --parallel
build/core/matnes-asm examples/ram-smoke.asm -o build/core/ram-smoke.nes
build/core/matnes-check trace --rom build/core/ram-smoke.nes \
  --instructions 2 --max-cycles 5
```

Sista kommandot visar `$C123:A9`, `$C125:85` och `$0010=$42` efter fem
programcykler. Exemplet är egen syntetisk kod, märkt CC0-1.0; inga spelassets
ingår. Alla tre interruptvektorer anges i källan med `.org` och `.word`.

## C++-API och utdata

```cpp
std::string matnes::translateAssemblyLine(const std::string line);
matnes::AssemblyImage matnes::assembleProgram(std::istream &stream,
                                             uint16_t origin = 0);
matnes::AssembledMemoryT matnes::assembleCode(std::istream &stream);
```

- `translateAssemblyLine` är det befintliga, originlösa enkelrads-API:t. Det
  ger **binära bytes**, inklusive eventuella nollbytes. Kommentarer accepteras,
  men etiketter och direktiv kräver ett programkontext via `assembleProgram`.
  Dess branchoperand förblir en redan kodad **rå relativ byte**, för kompatibilitet.
- `assembleProgram` returnerar en **gles 16-bitars CPU-adressbild**. `image.bytes`
  är en `std::map<uint16_t,uint8_t>` med bara uttryckligen emitterade adresser,
  inklusive uttryckliga nollor. Hål från `.org` finns inte i mappen. `image.labels`
  innehåller etikettadresser under versalnamn. Ingen padding, ROM-profil,
  resetvektor, iNES-header eller filskrivning impliceras.
- `assembleCode` behåller sin befintliga nollfyllda 2048-byte-array och origin 0,
  men använder nu samma tvåpassflöde. Alla emitterade adresser måste ligga
  `$0000..07FF`; hål i arrayen är nollor. Branchoperander här är **måladresser**,
  inte råa offsets, eftersom programkontexten känner instruktionsadressen.

Fel i mnemonik, syntax, adressläge, tal, etiketter, branchräckvidd eller utdata
kastar `std::invalid_argument`. Program-API:erna anger verkligt radnummer och
ursprunglig källrad, även när felet upptäcks under andra passet. I/O-fel ger
`std::runtime_error`. Ingen godtycklig halv bild returneras vid fel. Okänt
mnemonik/läge får aldrig bli NOP, BRK eller en tyst tom rad; verkliga tomrader
och kommentar-rader ger däremot inga bytes.

## Grundsyntax

Mnemonik, hexsiffror, register, direktiv och etiketter är case-insensitive.
Mellanslag, tabbar och CRLF accepteras mellan grammatikdelar, men inte inuti
ett tal. Instruktion och operand separeras av whitespace. Tal har `$` följt av
**1–4 sammanhängande hexsiffror**. Program-API:erna (ASM4) tar dessutom
decimal, binär, tecken, konstanter och uttryck; se [ASM4](#asm4--språk-för-riktiga-program).
Det originlösa enkelrads-API:t tar fortfarande bara hexliteraler.
Byteoperander måste dessutom rymmas i `$00..FF`; inga höga bitar
trunkeras.

| Form | Exempel | Bytes |
|---|---|---|
| Implied | `CLI` | `58` |
| Accumulator, explicit A | `ASL A` | `0A` |
| Immediate | `LDA #$42` | `A9 42` |
| Zero page | `ADC $AB` | `65 AB` |
| Zero page,X | `LDA $20,X` | `B5 20` |
| Zero page,Y | `LDX $20,Y` | `B6 20` |
| Absolut | `ADC $ABCD` | `6D CD AB` |
| Absolut,X | `LDA $1234,X` | `BD 34 12` |
| Absolut,Y | `LDA $1234,Y` | `B9 34 12` |
| (Zero page,X) | `LDA ($20,X)` | `A1 20` |
| (Zero page),Y | `LDA ($20),Y` | `B1 20` |
| Indirekt absolut | `JMP ($1234)` | `6C 34 12` |
| Relativ rå byte, bara enkelrads-API | `BNE $FE` | `D0 FE` |

Numerisk minnesoperand med 1–2 siffror väljer zero page om instruktionen har
det läget. Om endast motsvarande absoluta form finns används den: `JMP $20`
blir `4C 20 00`, `LDA $20,Y` blir `B9 20 00`. Med 3–4 siffror väljs absolut
uttryckligt: `LDA $0020` blir `AD 20 00`. Saknat absolut läge krymps inte tyst,
så `STX $0020,Y` är ett fel. Immediate och zero-page-pekare bedöms efter
värdegränsen även med inledande nollor. `ASL` utan explicit A avvisas.

`;` börjar en kommentar till radslut, även efter kod eller en etikett.
Kommentartext parsas inte som instruktioner eller tal.

## Etiketter och två pass

En etikett skrivs `namn:` före en instruktion eller ett direktiv, eller på en
egen rad. En etikett per rad stöds. Namnet börjar med bokstav eller `_` och
fortsätter med bokstäver, siffror eller `_`. Etiketten binds till den aktuella
adressen **före** radens instruktion/direktiv. Olika namn kan peka på samma
adress, men ett namn får inte definieras två gånger, oavsett skiftläge.

En operand eller ett datavärde kan vara ett ensamt etikettnamn. Framåt- och
bakåtreferenser stöds. Första passet buffrar raderna, definierar etiketter,
låser opkod/adresseringsläge/längd och reserverar alla emitterade adresser.
Andra passet löser bara värden; längden kan inte ändras. Ingen sökbar/omspolbar
indataström krävs.

**Alla symboliska minnesoperander väljer absolut läge**, också bakåtreferenser
och etiketter som senare visar sig ligga i zero page. Ingen implicit relaxation
eller explicit symbolisk zero-page-prefix finns ännu. Använd en numerisk
`$xx`-operand när ett zero-page-only-läge behövs. Symboler i immediate och
`(zp,X)`/`(zp),Y` behåller sina fasta byte-lägen och måste lösa till `$00..FF`;
annars blir det fel, inte en bredare instruktion. `JMP (etikett)` har wordoperand.
Explicit `A` är fortfarande accumulator för instruktioner som stöder det.

Exempel som bevisar låsta längder:

```asm
LDA target       ; AD 06 00, inte A5 06
BNE target       ; D0 01: target - PC efter branchen = 6 - 5
.byte $AA
target: NOP      ; adress $0006
LDA target       ; AD 06 00 även som bakåtreferens
```

## Direktiven

- `.org $xxxx` ändrar aktuell adress. Argumentet måste vara känt redan i
  första passet (ASM4: litteraler, tidigare konstanter och etiketter, uttryck).
  Det emitterar inga bytes. En origin som pekar in i redan reserverad utdata
  avvisas direkt. Bakåtflyttning till ett fortfarande oskrivet hål är tillåten.
- `.byte värde, värde, ...` emitterar minst ett bytevärde. Symboler kontrolleras
  mot bytegränsen efter upplösning.
- `.word värde, värde, ...` emitterar minst ett wordvärde i **little endian**.
  Framåtreferenser som reset-/rutinadresser kan användas.

Tomma listor, dubbla/trailing kommatecken, okända direktiv och överlappande
utdata avvisas. Även en delvis korsande utmatningsrange upptäcks, oavsett om
tidigare bytes är nollor. `$FFFF` är en giltig sista utmatningsadress, men en
word/instruktion som skulle fortsätta på `$10000` får inte wrap eller trunkeras.
Etiketter måste också rymmas i 16 bitar.

## Branch i program-API:erna

Alla åtta officiella branchinstruktioner tar en **måladress** i
`assembleProgram` och `assembleCode`, antingen hexliteral eller etikett.
Displacement beräknas från PC efter instruktionens två bytes och kontrolleras
mot **−128…127** innan någon byte skrivs. CPU:ns 16-bitars PC-wrap respekteras
vid adressgränsen. Utmatningsadresserna själva wrappar däremot aldrig.

```asm
.org $C000
again: NOP       ; EA
BNE later        ; D0 02
BEQ again        ; F0 FB (-5 från $C005 till $C000)
later: RTS       ; 60
```

`relativeBranchByte` är den rena `constexpr`-regel som den riktiga andra
passeringen använder. Dess +127/−128-gränser, ogiltiga +128/−129 och PC-wrap
testas också med `static_assert`.

## Verifiering och avgränsning

`test/assembler_test.cpp` behåller ASM1:s **151 unika officiella kodningar**
mot separat handskrivet bytefacit, inte CPU-tabellen som orakel. Dess gamla
förväntningar att kommentarer ännu avvisades har ersatts med att kommentarer
accepteras. `test/assembler_program_test.cpp` har **13** nya fall med oberoende
bytes och adresser för framåt/bakåt, båda branchgränserna och överskridanden,
låsta ordlängder inne i zero page, direktiv, case/kommentarer, dubbletter,
olösta etiketter, origin-/delöverlapp, radnummer, 16-bitars gräns och RAM-API.

```sh
cmake -S . -B build/core -DMATNES_BUILD_GUI=OFF -DCMAKE_BUILD_TYPE=Debug
cmake --build build/core --parallel
ctest --test-dir build/core --output-on-failure
```

- Native CTest **15/15**, även strikt GCC 12.2 och SDK-native-Clang med
  `-Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow`.
- Inga nya produktionsvarningar. Befintliga tabell/testvarningar och
  mls-testmakrots oanvända `this`-capture finns kvar; ingen global suppression.
  `clang-tidy` saknas.
- Emscripten bygger hela webbfrontenden. Alla **13 C++-sviter** passerar som
  WASM i Node, inklusive alla tre assemblersviterna och boot av CLI:ts eget
  genererade exempel. CLI:t självt körs native, inte i browsern.
- CPU-/buss-/referenstester använder fortfarande sina oberoende bytes och
  test-ROM:ar, inte denna assembler som orakel.

## ASM3:s fasta iNES-profil

`matnes-asm INPUT.asm -o OUTPUT.nes` använder `assembleNrom` och
`buildNromAssembly` från `assembler_rom.h`. Profilen är avsiktligt liten:

- iNES 1.0, mapper **0**, **16 KiB PRG** vid `$C000..FFFF`.
- **CHR-RAM**: noll CHR-ROM-banker och inga CHR-bytes i filen.
- Inga trainer-, batteri- eller övriga mapperflaggor; exakt **16400 byte**
  inklusive headern. Glesa PRG-hål fylls deterministiskt med `$FF`.
- Utelämnad första `.org` betyder `$C000` i just denna profil. Den generella
  `assembleProgram` behåller fortfarande default-origin 0.
- Alla emitterade adresser måste ligga `$C000..FFFF`. PRG:s hårdvaruspegel
  `$8000..BFFF` accepteras inte som alternativ utmatningsadress i denna profil.
  Minnesoperander som `STA $10` påverkas inte av denna utmatningsregel.
- Alla sex vektorbytes på `$FFFA..FFFF` måste vara **uttryckligen emitterade**.
  NMI, reset och IRQ/BRK måste peka på en uttryckligen emitterad byte i
  `$C000..FFF9`, inte på padding, RAM eller själva vektorfältet. Detta är
  strukturell validering; det bevisar inte att byteföljden är meningsfull kod.

Exemplets oberoende facit är kod `A9 42 85 10 4C 27 C1 40` på `$C123`,
vektorer `2A C1 23 C1 2A C1` på `$FFFA` och följande 16-byte-header:

```text
4E 45 53 1A 01 00 00 00 00 00 00 00 00 00 00 00
```

## Filfel och befintlig utfil

CLI:t ger exitkod **0** vid framgång och **1** för argument-, assembler-,
profil- eller I/O-fel. Utdatans föräldrakatalog måste redan finnas. En
befintlig icke-reguljär destination och en destination som är samma fil som
indatan avvisas, även när `filesystem::equivalent` hittar ett filalias.

Indata parsas och hela adressbilden/vektorerna valideras **före** utmatningen.
En exklusivt skapad temporär syskonkatalog används för att skriva den kompletta
ROM:en via **`saveRom(rom, stream)`**. Write/flush/close kontrolleras; först
sedan byts filnamnet med filesystem rename på samma filsystem. En befintlig
utfil tas aldrig bort i förväg. Om filsystemet inte tillåter namnbytet är det
ett fel, inte anledning att först radera originalet. Normala felvägar städar
temporärdata. Detta utlovar inte fsync-beständighet vid strömavbrott eller
städning efter en dödad process.

`test/assembler_cli.cmake` kör det **verkliga CLI:t** som CTest-fixture och
kontrollerar header/storlek/maskinkod/vektorer mot fasta bytes. Det testar
syntax, branchräckvidd, överlapp, saknade/ogiltiga vektorer, fel adressfönster,
argument, saknad indata/föräldrakatalog, katalogdestination, indata=utdata,
bevarande av befintlig fil vid fel, avsaknad av halv ROM, deterministisk
ersättning, filnamn med mellanslag och städade temporärkataloger.
`test/assembler_rom_test.cpp` testar dessutom profilen separat med
handskrivna bilder och `constexpr/static_assert` på adressregeln. Den läser
CLI:ts genererade ROM, jämför **varje byte**, laddar den via `loadRom`, bootar
`NromMachine` från `$C123` och verifierar `$0010=$42` efter exakt fem tick.
CTest-fixtureberoendet gör att CLI:t körs även vid `ctest -R assembler_rom`.

För det samlade WASM-testet läggs `test/assembler_rom_test.cpp` och
`src/assembler_rom.cpp` till. Definiera
`MATNES_GENERATED_ROM=\"/assembled-smoke.nes\"` och bädda in den egna filen med
`--embed-file build/core/asm-cli-fixture/ram-smoke.nes@/assembled-smoke.nes`.
Det är bara vårt egna licensierade exempel, inte extern testdata eller spel.

Bredare mapper-/ROM-format, makron och andra språkfunktioner ingår inte.
B1 och spelmaskinen har inte påbörjats i denna leverans.

## ASM4 – språk för riktiga program

ASM4 bygger vidare på samma tvåpassassembler (`assembleProgram`, `assembleCode`,
`assembleFile` och `matnes-asm`). Allt från ASM1–ASM3 gäller oförändrat; bara
saker som tidigare var fel (t.ex. `.byte $01+2`) har blivit giltiga.

**Litteraler.** `$1F` (1–4 hexsiffror), `123` (decimal), `%0101_0011` (binär,
högst 16 siffror, `_` som avskiljare) och `'A'` (ett ASCII-tecken; escape
`\n \r \t \0 \\ \' \"`). Tecken och strängar behåller skiftläget; namn,
mnemonik och register är fortfarande case-insensitive.

**Konstanter.** `NAMN = uttryck` på egen rad (efter en ev. etikett). Namn och
etiketter delar namnrymd; en dubblett är fel. En konstant får referera till
senare symboler; den löses då i andra passet, och cirkulära definitioner ger
fel. `AssemblyImage::constants` innehåller de slutliga värdena.

**Uttryck.** `+ - * / & | ^ << >>` med C:s prioritet (`* /` före `+ -` före
`<< >>` före `&` före `^` före `|`), vänsterassociativt, parenteser och unära
`-`, `<uttryck` (låg byte) och `>uttryck` (hög byte; operanden måste ligga i
`0..$FFFF`). Heltalsdivision, division med noll är fel. Slutvärdet kontrolleras
mot operandens bredd: inga negativa värden och ingen tyst trunkering.
En operand som **börjar** med `(` är indirekt adressering, som tidigare; skriv
`LDA 3*(1+2)` i stället för `LDA (1+2)*3`. I immediate är `#(1+2)*3` däremot ett
vanligt uttryck.

**Zero page.** Ett minnesoperanduttryck väljer zero page bara när dess värde är
känt redan i första passet utan etiketter, dvs. byggt av litteraler och
konstanter definierade **före** användningen, och ligger i `$00..FF`. En ensam
hexliteral följer ASM2-regeln (1–2 siffror zero page, 3–4 absolut).
Etiketter, framåtkonstanter och allt annat väljer absolut, så längden ändras
aldrig mellan passen. En konstant som sätts till en tidigare etikett
(`PEKARE = var`) räknas som konstant och kan alltså ge zero page.

```asm
PTR = $10
LDA PTR          ; A5 10
LDA LATER        ; AD 20 00 (framåtkonstant: absolut)
LATER = $20
LDA #<message    ; A9 lo
LDX #>message    ; A2 hi
```

**Lokala etiketter.** `@namn:` gäller till nästa globala etikett; referenser
`@namn` löses inom samma globala etikett. I `AssemblyImage::labels` heter de
`GLOBAL@NAMN` (eller `@NAMN` före första globala etiketten).

**Direktiv.**
- `.res N` reserverar N bytes utan att emittera (hålet fylls med `$FF` i
  NROM-profilen); `.res N, fyll` emitterar N kopior av fyllvärdet.
- `.align N` flyttar adressen till nästa multipel av N (1..65536) på samma sätt,
  med valfritt fyllvärde: `.align 256, $00`.
- `.ascii "text"` emitterar strängens bytes utan avslutande noll. `.byte` tar
  också strängar: `.byte "Hej", 0`.
- `.include "fil"` måste stå ensam på raden och läses relativt den inkluderande
  filen. Cykler och nästling djupare än 32 nivåer är fel.
- `.incbin "fil"[, offset[, längd]]` emitterar filens bytes, relativt den
  inkluderande filen.
- `.org`, `.res`, `.align` och `.incbin`-argument måste vara kända i första
  passet (litteraler, tidigare konstanter eller tidigare etiketter).

**Fel** anger fil (när källan är en fil) och rad: `sub/defs.asm: line 2: ...`.
`assembleProgram(stream, origin)` utan sökväg löser inkluderingar relativt
arbetskatalogen; `matnes-asm` skickar indatafilens sökväg.

Tester: `test/assembler_asm4_test.cpp` kontrollerar exakta bytes för varje
konstruktion, include/incbin i temporära kataloger samt felfall; de tidigare
ASM1–ASM3-sviterna körs oförändrade (två fall som tidigare krävde fel för
`$01+2` och `target+1`, och felmeddelandet för en okänd `.org`, uppdaterades).

## ASM5 – grafik in i ROM:en

`matnes-asm IN.asm -o UT.nes [--nrom 128|256] [--chr TILES.chr] [--mirroring horizontal|vertical] [--symbols UT.sym]`

- `--nrom 128` (standard): 16 KiB PRG vid `$C000..FFFF`, som ASM3.
  `--nrom 256`: 32 KiB PRG vid `$8000..FFFF`; utelämnad första `.org` betyder
  då `$8000`. Emitterade adresser och vektormål måste ligga i fönstret.
- **CHR-ROM (8 KiB)** kommer antingen från programmets CHR-segment eller från
  `--chr FIL` (högst 8192 byte, utfylls med `$00`). Båda samtidigt är fel.
  Utan någon av dem blir det CHR-RAM som tidigare.
- `.segment "CHR"` växlar till en egen adressrymd `$0000..1FFF` (en `.org`
  där gäller CHR-adresser); `.segment "CODE"` växlar tillbaka och fortsätter
  där koden slutade. Etiketter i CHR-segmentet får CHR-adresser, vilket ger
  tilenummer med `etikett / 16`. Hål i CHR-ROM blir `$00`. `.incbin` av en
  `.chr`-fil fungerar i segmentet.
- `--mirroring vertical` sätter iNES flags 6 bit 0 (standard horisontell).
- API: `buildNrom(image, NromLayout{prgKiB, verticalMirroring, chrData})`,
  `nromPrgStart(layout)`; `AssemblyImage::chr` innehåller CHR-segmentet.
  `buildNromAssembly(image)` är oförändrat ASM3-profilen.

`matnes-png2chr BILD.png -o TILES.chr` läser en **indexerad PNG** (färgtyp 3,
bitdjup 1/2/4/8) och skriver NES:ens tvåplansformat: 16 byte per 8×8-ruta,
först plan 0 (bit 0 av varje pixelindex) för rad 0–7, sedan plan 1, pixeln
längst till vänster i bit 7. Rutorna läses radvis; 128×128 bildpunkter
(16×16 rutor) är en hel mönstertabell, 128×256 båda. Bredden måste vara en
multipel av 8 och högst 128, höjden en multipel av 8, högst 512 rutor, och
**palettindex 0–3** (index, inte RGB, eftersom indexet är NES-färgplatsen).
Avkodaren (`src/png_indexed.*`) är egen och beroendefri: zlib/deflate med alla
blocktyper, alla fem radfilter, CRC- och Adler-kontroll; sammanflätade bilder
och andra färgtyper avvisas med tydligt fel.

Tester: `test/chr_test.cpp` (känd ruta → exakt 16 byte, alla filter och
bitdjup, 128×128 med dynamisk Huffman, fel för fem färger, fel storlek,
RGB, interlace, CRC, zlib-fel), `test/assembler_nrom_test.cpp` (NROM-256,
CHR-segment, `--chr`-data, konflikter, `.incbin` i CHR) och
`test/asm5_cli.cmake` (PNG → CHR → ROM → `matnes-check frames`). Testbilderna
genereras av `test/png_fixtures.py` (CC0). `examples/tests/chr.asm` visar
rutorna från `examples/tests/chr.png` på skärmen.

## FME-7-layout för testprogram

`matnes-asm IN.asm -o UT.nes --fme7 PRG_KIB --chr TILES.chr` bygger en mapper
69-ROM (iNES 1.0, PRG 16–512 KiB i tvåpotens):

- `.segment "CODE"` måste ligga i `$E000..FFFF` och blir den fasta sista
  8 KiB-banken. Utelämnad första `.org` betyder `$E000`.
- `.segment "BANKn"` (n = 0..63, under den fasta banken) fyller bank n.
  Adresserna assembleras för det fönster (`$8000`, `$A000` eller `$C000`)
  koden använder. Två fönster får inte skriva samma bankoffset.
- CHR-ROM tas från `--chr`, ett helt antal 1 KiB-banker upp till 256 KiB,
  utfyllt med nollor till 8 KiB-enheter.

Kortet är FME-7, men iNES-mapper 69 skiljer inte FME-7 från 5B, så kör med
`matnes-check ... --board fme7 --region ntsc|pal`. Exempel:
`examples/tests/fme7.asm` (TROM fme7).
