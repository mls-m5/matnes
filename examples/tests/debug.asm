; SPDX-License-Identifier: CC0-1.0
; TROM debug: original matnes test program for DBG1, no game code or assets.
; Prints "HEJ $2A" through the debug port, stores $2A in $0010 at label
; `store`, then idles. CTest checks the port text, a breakpoint on `store`
; and a write watch on $0010 that must report the PC of `store`.

.org $C000
reset:
    SEI
    CLD
    LDX #$FF
    TXS
    LDA #<hello
    LDX #>hello
    JSR dbg_print
    LDA #$2A
    JSR dbg_hex
    JSR dbg_newline
    LDA #$2A
store:
    STA $10
idle:
    JMP idle

nmi:
irq:
    RTI

hello:
    .byte "HEJ $", 0

.include "../lib/debug.asm"

.org $FFFA
.word nmi, reset, irq
