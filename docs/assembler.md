# Assembler – ASM1 och ASM2

Assemblern ingår i `matnes_core` och i det huvudlösa CMake/CTest-bygget.
ASM1:s instruktioner kompletteras nu med ett tvåpassflöde för etiketter,
kommentarer och datadirektiv. **iNES-skrivning och ett ROM-CLI hör till ASM3**
och är inte implementerade här.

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
**1–4 sammanhängande hexsiffror**. Decimal-, binär- och negativa litteraler,
uttrycksaritmetik, strängar samt low/high-byte-operatorer stöds inte i denna
version. Byteoperander måste dessutom rymmas i `$00..FF`; inga höga bitar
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

- `.org $xxxx` ändrar aktuell adress. Argumentet måste vara en numerisk
  16-bitars hexliteral, känd redan i första passet; ingen symbolisk origin.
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

- Native CTest **13/13**, även strikt GCC 12.2 och SDK-native-Clang med
  `-Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow`.
- Inga nya produktionsvarningar. Befintliga tabell/testvarningar och
  mls-testmakrots oanvända `this`-capture finns kvar; ingen global suppression.
  `clang-tidy` saknas.
- Emscripten bygger hela webbfrontenden. Alla **12 C++-sviter** passerar som
  WASM i Node, inklusive båda assemblersviterna. Utöka tidigare samlade
  WASM-testkommando med `test/assembler_program_test.cpp`.
- CPU-/buss-/referenstester använder fortfarande sina oberoende bytes och
  test-ROM:ar, inte denna assembler som orakel.

ASM3:s iNES-profil, filskrivning, CLI och end-to-end-ROM-exempel är inte påbörjade.
