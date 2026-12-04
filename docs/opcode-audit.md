# A2: officiell 6502-opkodtabell

## Referens och kontroll

Referens: [Obelisk 6502 Instruction Reference](https://www.nesdev.org/obelisk-6502-guide/reference.html),
hämtad 2026-12-03 (sidans uppdateringsdatum: 2008-02-17).
`test/official_opcodes.h` transkriberar tabellernas faktauppgifter separat,
grupperade per instruktion: samtliga **151** officiella opkoder med instruktion,
adresseringsläge, längd, grundcykler och villkorlig cykelkostnad. Denna fixture
är inte genererad från emulatorns tabeller eller assembler.

`test/opcode_test.cpp` jämför samma `instructionModes` som `Cpu::tick()` använder,
både med `static_assert` och `mls-unit-test`. Kontrollen jämför dessutom faktiska
instruktions- och adresseringsfunktionspekare. Varje officiell kod förekommer
exakt en gång; övriga 105 koder är `Illegal` utan handlers. Inofficiella opkoder
är inte implementerade i A2.

## Rättelser

- `$81`: STA `(zp,X)`; `$82` är inte officiell.
- `$88`: DEY; `$89` är inte officiell.
- `$8A`: TXA; `$8B` är inte officiell.
- `$8C`: STY absolut; `$8D`: STA absolut.
- `$20`: JSR absolut, tre byte och sex grundcykler.
- Alla åtta branch-opkoder har relativt läge, två byte och två grundcykler.
- BRK:s sju grundcykler hör till implied, inte relative.
- `$6C` använder indirekt-adresshandlern `absoluteIndirect`, inte den gamla
  enkla minnesläsningen `indirect`. Båda interna lägesnamnen `Indirect` och
  `AbsoluteIndirect` får längd tre och använder samma femcykelregel.
- `ConditionalCycles` skiljer indexerad sidkostnad från branchens kostnad:
  `PageCross` = +1 vid sidbyte; `BranchTakenAndPageCross` = +1 om tagen och
  ytterligare +1 om den tagna branchen korsar en sida. Stores och RMW har fast
  grundkostnad och ingen villkorlig indexkostnad.

Körtidstester använder handskrivna bytes på den riktiga CPU/RAM-bussen:
`A9 42 A0 11 8D 34 02` ger `$0234=$42` efter åtta cykler, inte `$11`.
Separata prov täcker STY/STX absolut, STA `(zp,X)`, DEY/TXA, ej tagen BNE,
JSR:s operandlängd/grundcykler samt fel för `$02/$82/$89/$8B` med PC och opkod
i diagnostiken. Alla körningar har fast tick-budget.

## Avgränsning mot A3/A4

Detta är en **dekodnings- och metadatagrind**, inte bevis för korrekt CPU.
Sidkostnad och branchkostnad är verifierade som metadata; indexerade läsningar
kopplar ännu inte in sidkostnaden dynamiskt. Tagna brancher, negativa relativa
operander, zero-page-wrap, `(zp),Y`, indirekt JMP:s målberäkning och NMOS-wrap,
ALU-flaggor samt stack/returadresser återstår i A3. Exempelvis bevisar ett grönt
JSR-test här varken stackplacering eller RTS. BRK är en byte i referensens
dekodningstabell; dess särskilda returadress efter utfyllnadsbyten och
avbrottssekvens hör till senare arbete.

A4 återstår för faktiska busscykler, dummy-läsningar, store/RMW-timing och
avbrottssekvenser. Även med rätt handler kan adresseringsfunktionen fortfarande
läsa ett I/O-register i onödan före en store. Utförandet sker ännu på första
tick följt av nedräkning. Ändra inte dessa semantiker genom specialfall i
opkodtabellen.

## Validering

- Huvudlös Debug-build, GCC 12.2: CTest **8/8**.
- Huvudlös strikt Debug-build: CTest **8/8**, flaggor
  `-Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow`.
- Inga nya projektvarningssignaturer jämfört med A1:s strikta bygglogg;
  inga varningar från de nya testfilerna. Befintliga CPU-/tabellvarningar
  lämnas till relevanta senare uppgifter.
- Clang/clang-tidy finns inte i miljön och har inte körts.

## Inofficiella opkoder

CPU:n avkodar nu alla stabila inofficiella NMOS-opkoder enligt nesdev
"CPU unofficial opcodes":

- **RMW-kombinationer** (sju adresseringslägen var): SLO, RLA, SRE, RRA, DCP och
  ISB. De följer de officiella RMW-sekvenserna: läs, skriv tillbaka, skriv
  resultat; indexerade former alltid i den långa formen.
- **SAX och LAX** i fyra respektive sex lägen.
- **Immediate:** ANC (`$0B`/`$2B`), ALR, ARR, SBX och SBC-aliaset `$EB`.
- **NOP-varianterna** i implied-, immediate-, zp-, zp,X-, abs- och abs,X-läge
  (de läser sin operand och tar sidkorsningscykeln).
- **Instabila:** LAS, SHA, SHX, SHY och TAS med regel "AND (högbyte+1)" och
  högbyte-ersättning vid sidkorsning. ANE (magiskt värde `$EE`) och LXA (`$FF`,
  alltså A = X = operand, som blarggs `instr_test` förväntar).

JAM-opkoderna (`$02`, `$12`, … `$F2`) är fortfarande `Illegal` och ger
diagnostiken "invalid opcode". Tabellposterna har fältet `official`. Assemblern
och invarianttestet för de 151 officiella opkoderna använder bara officiella
poster, så `matnes-asm` accepterar fortfarande inga inofficiella mnemonics.

Verifiering: `test/unofficial_test.cpp` jämför alla 93 poster med en
oberoende transkriberad tabell (instruktion, läge, cykler, sidkorsning). Den
kör också exempel med handräknade resultat för varje grupp, cykelantal och
SHx-lagringar. Lokalt: `nestest` matchar hela loggen (8 991 instruktioner,
`--test-mode nestest` kräver nu fullständig logg om den inte stannar vid en
JAM) och Blarggs `instr_test-v5` passerar 16 av 16 enskilda tester.
