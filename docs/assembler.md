# Assembler – ASM1: numeriska instruktioner

Den befintliga assemblern ingår nu i `matnes_core` och i det huvudlösa
CMake/CTest-bygget. Detta är **ASM1**, inte en ROM-byggare eller en tvåpassassembler.
Etiketter, kommentarer och direktiv hör till ASM2; ROM-format och ett CLI till
ASM3. Dessa delar är ännu inte implementerade.

## Befintligt C++-API

```cpp
std::string matnes::translateAssemblyLine(const std::string line);
matnes::AssembledMemoryT matnes::assembleCode(std::istream &stream);
```

Första funktionen ger **binära bytes**, inklusive eventuella nollbytes, inte en
nollterminerad textsiffra. Andra funktionen packar instruktionerna sekventiellt
från offset 0 i den befintliga nollfyllda 2048-byte-arrayen. Den skapar ingen
CPU-origin, resetvektor, iNES-header eller ROM-fil.

Fel i mnemonik, syntax, adressläge, tal eller utmatningsstorlek ger
`std::invalid_argument`. `assembleCode` lägger till det verkliga radnumret,
även när tomrader föregår felet. Källraden följer med diagnostiken. Läsliga
parserfel anger också operandkolumn. I/O-fel ger `std::runtime_error`.
Inget okänt namn eller ogiltigt instruktion/läge-par får bli NOP, BRK eller
en tyst tom rad. Endast en verkligt tom/blank rad ger inga bytes.

## Syntax och lägesval

Mnemonik, hexsiffror och X/Y/A kan skrivas med gemener eller versaler.
Mellanslag, tabbar och CRLF accepteras mellan grammatikdelar, men inte inuti
ett tal. Instruktion och operand separeras av whitespace. Tal skrivs med `$`
och **1–4 sammanhängande hexsiffror**; decimal-, binär- och negativa litteraler
är inte del av denna första version. Byteoperander måste dessutom vara
`$00..FF`; inga höga bitar trunkeras.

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
| Relativ rå byte, se nedan | `BNE $FE` | `D0 FE` |

Wordoperander skrivs alltid **låg byte först**. En minnesoperand med 1–2
hexsiffror väljer zero page om instruktionen har det läget. Om endast den
motsvarande absoluta formen finns används den: `JMP $20` blir `4C 20 00`,
`LDA $20,Y` blir `B9 20 00`. Med 3–4 siffror väljs absolut uttryckligt:
`LDA $0020` blir `AD 20 00`, inte `A5 20`. Ett uttryckligt absolut läge som
saknas får inte krympas tyst, t.ex. `STX $0020,Y` är ett fel. Immediate och
zero-page-pekare bedöms efter värdegränsen även med inledande nollor.

Eftersom ASM1-API:t saknar origin/instruktionsadress är en numerisk
branchoperand här en **redan kodad relativ byte**: `$FE` betyder byte FE,
vilken CPU:n tolkar som −2. Detta är inte en beräkning från en måladress.
Etikett-/måladressberäkning med signed −128…127-gränskontroll lämnas till ASM2.
Alla åtta officiella branchinstruktioner stöds som rå-byte-form i ASM1.

Exempel på tydliga fel:

```text
STA #$42         ; STA har inget immediate-läge
STY $20,Y        ; varken zp,Y eller abs,Y finns för STY
LDA ($20),X      ; korrekt suffix är ),Y
LDA ($1234,X)    ; pekaren måste rymmas i zero page
LDA #$100        ; immediate måste rymmas i en byte
LDA $10000       ; word får inte överstiga fyra hexsiffror
LDA $AB CD       ; whitespace får inte sammanfoga två tal
```

Kommentarerna i detta dokument är förklarande text: `;` stöds **inte ännu**
i själva ASM1-indatan. `.org`, `.byte`, `.word` och etiketter avvisas likaså
uttryckligt tills ASM2 implementeras. `ASL` utan explicit A avvisas i ASM1.

## Implementering och regression

Regexkedjan har ersatts med en liten parser med gränskontrollerad
`from_chars`-avkodning och kontroll att hela operanden konsumerats. Lägesval
slår upp giltiga instruktion/läge-par i den A2-granskade 6502-tabellen.
De gemensamma lookup-funktionerna returnerar nu `Illegal` vid okänt namn/par,
inte NOP, en prefixträff på tre bokstäver eller en falsk opcode 0.
`getInstructionEnum(const char*)` har också ett definierat returvärde för
alla vägar, inklusive tom sträng och nullpekare.

`test/assembler_test.cpp` använder nu aktuellt `mls-unit-test`. Ett separat
handskrivet facit med **151 unika officiella opkoder** testar exakta bytes;
facit hämtas inte från CPU-tabellen eller assemblerns egna uppslag.
Referens för faktauppgifterna:
[Obelisk 6502 Instruction Reference](https://www.nesdev.org/obelisk-6502-guide/reference.html).
Tidigare felaktigt big-endian-ADC-facit har rättats till `6D CD AB`.

Sju testfall täcker dessutom roadmapens fyra regressionsexempel, alla
indexkonflikter, byte-/wordgränser, nollbytes, whitespace/case, ogiltiga värden,
mnemonik/läge-fel, trailing garbage, radnummer, 2048-byte-gräns och I/O-fel.
CPU-/buss-/referenstester använder fortfarande sina oberoende handskrivna
bytes och test-ROM:ar, inte denna assembler som orakel.

## Verifierat

```sh
cmake -S . -B build/core -DMATNES_BUILD_GUI=OFF -DCMAKE_BUILD_TYPE=Debug
cmake --build build/core --parallel
ctest --test-dir build/core --output-on-failure
```

- Native CTest **12/12**, även strikt GCC 12.2 och SDK-native-Clang med
  `-Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow`.
- Inga nya varningar från produktionsändringarna. Befintliga tabell/testvarningar och
  mls-testmakrots oanvända `this`-capture finns kvar; ingen global suppression.
  Den gamla saknade-retur-varningen i mnemonic-uppslaget är borta.
- Emscripten bygger hela webbfrontenden. Alla **11 C++-sviter** passerar som
  WASM i Node, inklusive assemblerns 151 exakta kodningar. Utöka det tidigare
  samlade WASM-testkommandot med `test/assembler_test.cpp` och `src/assembler.cpp`.
- `clang-tidy` saknas. Inga GUI-, etikett-, direktiv- eller ROM-CLI-funktioner
  har lagts till i ASM1.
