# A4: CPU-busscykler och avbrott

## Ett produktionsspår

`Cpu::tick()` kör nu ett mikrosteg i en instruktion eller reset/avbrottssekvens.
Opkodhämtningen gör bara en läsning och ökar PC. Adresseringslägena delar
sekvenser som slutar i läsning, store eller RMW; ALU-funktionerna från A3
återanvänds. JSR/RTS, BRK/RTI, stack och branch har egna korta sekvenser.
Det finns ingen alternativ snabb instruktionstolk och ingen nedräknare som
ersätter riktiga busscykler. Äldre direkta `constexpr`-instruktions- och
adresshjälpare finns för kompatibilitet med statiska tester/metadata, men är
inte en andra exekveringsslinga.

Varje tick av de 151 officiella opkoderna gör exakt en fysisk läsning eller
skrivning. Exempel:

| Instruktion | Busscykler efter opkodhämtningen |
|---|---|
| STA absolut | operand låg, operand hög, **skriv mål** |
| INC absolut | operand låg, operand hög, läs mål, skriv gammalt, skriv nytt |
| LDA absolut,X | operand låg, operand hög, läs preliminär adress; läs korrigerad adress endast vid sidbyte |
| STA absolut,X | operand låg, operand hög, dummy-läs preliminär adress, skriv korrigerad adress |
| INC absolut,X | operand låg, operand hög, dummy-läs, läs mål, skriv gammalt, skriv nytt |
| Branch ej tagen | relativ operand |
| Branch tagen | relativ operand, dummy-läs PC efter operand, eventuell dummy-läs med korrigerad låg byte men gammal hög byte |

Absolut STA läser inte I/O-målet. En indexerad store gör däremot den dummy-read
som hårdvaran faktiskt gör, även när den preliminära adressen är samma som målet.
Zero-page-indexering läser oindexerad bas under dummy-cykeln; `(zp,X)` gör detta
före pekarläsningarna. `(zp),Y` använder samma preliminära/korrigerade sidregel
som absolut indexering. JMP indirekt behåller NMOS-wrap vid `$xxFF`.

`IBusObserver` kan kopplas till CPU:n med `observeBus()` och ser en transaktion
per fysisk bussåtkomst, även internt RAM och dummy-åtkomster. Den är valfri och
icke-ägande; debuggerns `peek` och `instructionTrace` rapporterar inga busscykler
och läser aldrig via en vanlig I/O-läsning.

## Reset och spårets offset

`start()` är **kallstart**: S initieras till `$00`, därefter kör samma ordinarie
tick-väg sju resetcykler, så S slutar på `$FD`. Reset läser PC två gånger,
läser tre stackadresser med dekrement och läser `$FFFC/$FFFD`; inga stackbytes
skrivs. `requestReset()` begär i stället varm reset vid nästa instruktionsgräns,
bevarar register/RAM och dekrementerar befintligt S tre gånger. Resetlinjens
analoga/asynkrona förlopp modelleras inte.

A1:s instruktioner/register och relativa programcykler är oförändrade, men
reset räknas nu med i den absoluta CPU-klockan:

```text
CYC:7 PC:$C123:A9 A:00 X:00 Y:00 P:24 SP:FD
CYC:9 PC:$C125:85 A:42 X:00 Y:00 P:24 SP:FD
CYC:12 PC:$C127:4C A:42 X:00 Y:00 P:24 SP:FD
```

`matnes-check --max-cycles` räknar programcykler efter kallstart; fem betyder
fortfarande exakt två slutförda instruktioner och `$0010=$42`. Spåret/loggens
absoluta klocka är då 12. CTest kontrollerar både offset och budget.

## IRQ/NMI: insignal, sampling och bussekvens

`setIrqLine(true)` och `setNmiLine(true)` betyder **logiskt aktiv** signal;
inte hög elektrisk nivå på 6502:s aktiva-låga pinnar. IRQ är nivåbaserad, NMI
flanklatchad (false→true); ett fall efter en NMI-flank raderar inte latchen.
Inputs sätts mellan tick-anrop. I början av nästa tick sparas insignalernas
läge från föregående cykel: en ändring i en busscallback under innevarande
tick kan inte påverka samma ticks avbrottspollning.

Normala instruktioner pollar på sista cykeln, före nästa opkodhämtning. CLI,
SEI och PLP använder I från före instruktionen; RTI har redan återställt I
före sin poll. Branch pollar vid operandcykeln och, vid sidbyte, vid sista
fixup-cykeln, inte under den mellanliggande tagna cykeln. En redan pollad IRQ
förblir accepterad även om den yttre nivån faller före inträdet. En nivå som
försvinner **före** pollning lämnar däremot ingen IRQ-latch.

NMI har prioritet över accepterad IRQ. Ingen instruktion avbryts halvvägs:
först slutförs dess sista busscykel, sedan börjar avbrottets sju cykler:

1. Läs PC, utan inkrement.
2. Läs samma PC igen.
3. Pusha PCH.
4. Pusha PCL.
5. Pusha P med B=0, bit 5=1.
6. Läs vektorns låga byte och sätt I.
7. Läs hög byte och sätt PC.

NMI använder `$FFFA/B`, IRQ `$FFFE/F`. BRK använder samma typ av sekvens men
har sin opkodhämtning på cykel 1, läser/inkrementerar padding-byte på cykel 2
och pushar B=1 samt PC efter padding-byte. RTI återställer faktiska flaggor
och retur-PC från stacken. En NMI som väntar före status-push kan hijacka
BRK/IRQ:s vektor utan att ändra det B som respektive orsak pushar. Vektorvalet
är låst därefter. Sekvenserna själva pollar inte, så minst en instruktion i
handlern körs före nästa avbrott.

`atInstructionBoundary()` anger att nästa tick kan hämta en instruktion, inte
att ett redan accepterat avbrott väntar. `instructionTrace()` lämnar därför
inte ett falskt instruktionsspår för avbrottets bortkastade opkodläsning.

Referens: [NESdev CPU interrupts](https://www.nesdev.org/wiki/CPU_interrupts),
inklusive branchpollning, fördröjt I, hijacking och tick-för-tick-sekvenser,
samt [6502-adresseringslägen](https://www.nesdev.org/wiki/CPU_addressing_modes)
(kontrollerade 2026-12-03). Ingen φ1/φ2-analogmodell, RDY/DMA eller periferiklocka
ingår här; maskinens ordning mellan CPU-buss och periferiklockor hör till B1.

## Verifiering

`test/cpu_bus_test.cpp` använder `mls-unit-test`, en testkomponent för övre
minnet och en bussobservatör som även ser intern RAM-trafik. 25 testfall
kontrollerar:

- alla 151 officiella opkoder: exakt en åtkomst varje tick och oberoende
  referenstabells totala cykelantal;
- exakta adresser, riktningar och värden för stores, RMW, indexdummy, pekarwrap,
  branchdummy samt JSR/RTS;
- sju kalla/varma resetläsningar, IRQ mitt i STA, NMI-latch och prioritet,
  BRK/RTI, I-maskering och fördröjt I, branchpollningspunkter,
  IRQ-acceptans samt tidig/sen NMI-hijack;
- att peek/spår är osynliga för den fysiska bussen.

Alla körningar har fast tick-budget. A1–A3:s tester är kvar.

Resultat: huvudlös CTest **10/10** i Debug, strikt GCC 12.2 och strikt
SDK-native-Clang, med
`-Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow`.
Inga varningar i ändrad produktionskod. Clang rapporterar som tidigare
mls-testmakrots oanvända `this`-capture; äldre tabell/testvarningar är kvar.
`clang-tidy` saknas.

Emscripten bygger hela webbfrontenden. Samtliga **9 C++-sviter** körda gröna som
WASM i Node. Använd kommandot i [A3-dokumentet](cpu-semantics.md), med
`test/cpu_bus_test.cpp` tillagt i testfillistan; samma inbäddade RAM-ROM och
4 MiB teststack. Detta är inte browser- eller extern test-ROM-acceptans.

Bussvitens 25 fall passerar även GCC ASan+UBSan med leak-kontroll avstängd.
Första sanitizerprocessen gav bara `AddressSanitizer:DEADLYSIGNAL` utan
användbar rapport; efterföljande körningar, inklusive verbose och slutlig
25-fallssvit, passerade.
Den första processkraschen är inte förklarad och räknas inte som verifierad
stabilitet för sanitizerstart i denna miljö.

ASM1 och A5 har inte påbörjats; ingen extern ROM-svit antas passerad.
