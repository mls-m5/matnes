# Felsökning i terminalen (DBG1)

## Debugporten `$401B`

`matnes-check ... --debug-port` skriver varje CPU-skrivning till `$401B` som ett
tecken på stderr; `$0A` avslutar raden. Adressen ligger i det oanvända
testområdet `$4018..401F`, som riktig hårdvara ignorerar. Porten är en passiv
bussobservatör: skrivningen tar samma cykel som annars och lämnar öppen buss
som vilken oavkodad skrivning som helst. Utan flaggan syns ingenting.
Flaggan fungerar med alla kommandon (`trace`, `blargg`, `frames`, `run`).

`examples/lib/debug.asm` (CC0) är ett `.include`-bart bibliotek:

```asm
    LDA #<message
    LDX #>message
    JSR dbg_print      ; nollterminerad sträng, använder $FE/$FF, A och Y
    LDA $10
    JSR dbg_hex        ; A som två hexsiffror
    JSR dbg_newline
message: .byte "HEJ $", 0
.include "../lib/debug.asm"
```

## Symbolfil

`matnes-asm IN.asm -o UT.nes --symbols UT.sym` skriver en rad `ADRESS NAMN` per
etikett (lokala som `GLOBAL@LOKAL`) och därefter konstanter vars värde ryms i
`$0000..FFFF`. Adressen är fyra hexsiffror.

## `matnes-check run`

```sh
matnes-check run --rom UT.nes --frames N [--symbols UT.sym] [--break PC|etikett]
                 [--watch ADR[:r|w|rw]] [--dump-ram] [--dump-ppu] [--ppm BILD.ppm]
                 [--debug-port] [--board ...]
```

Kör huvudlöst tills N bilder publicerats (samma cykelbudget som `frames`:
två bildrutor per bild), en brytpunkt nås eller en bevakad adress används.
Brytpunkten stoppar **före** instruktionen; bevakningen stoppar efter den cykel
som läste/skrev och anger instruktionens opkodsadress. Utskriften visar orsak
och cykel, CPU-register, de senaste 16 instruktionerna med etikettnamn,
`--dump-ram` (`$0000..07FF`) och `--dump-ppu` (registerpeek, palett-RAM, OAM och
CIRAM). `--ppm` sparar senaste bild som i `frames`. Avslutningskod 0 vid stopp,
1 om budgeten tar slut.

```text
STOP: watch write $0010 = $2A by PC $C016 (STORE) cycle=214
CPU: PC:$C018 (IDLE) A:2A X:C0 Y:05 P:24 SP:FF
```

Tester: `test/debug_tools_test.cpp` (portens text, att observationen inte
ändrar tid/öppen buss, brytpunktens cykel mot oberoende stegning, bevakningens
PC, symbolfilen) och `test/dbg_cli.cmake` (hela kedjan med `examples/tests/debug.asm`).
