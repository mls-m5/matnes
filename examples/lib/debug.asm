; SPDX-License-Identifier: CC0-1.0
; matnes debug port helpers (DBG1). With `matnes-check ... --debug-port`, CPU
; writes to $401B are printed on stderr and $0A ends the line. Real hardware
; ignores $401B, so the calls are harmless there. `.include` this file where
; the code should live (inside the ROM area, outside the vectors).
;
;   LDA #<message       ; print a zero-terminated string
;   LDX #>message
;   JSR dbg_print
;   LDA value           ; print A as two hex digits
;   JSR dbg_hex
;   JSR dbg_newline
;
; dbg_print uses the two zero-page bytes at DBG_PTR ($FE/$FF) and clobbers
; A and Y; dbg_hex and dbg_newline clobber A only.

DEBUG_PORT = $401B
DBG_PTR = $FE

dbg_print:
    STA DBG_PTR
    STX DBG_PTR+1
    LDY #0
@next:
    LDA (DBG_PTR),Y
    BEQ @done
    STA DEBUG_PORT
    INY
    BNE @next
@done:
    RTS

dbg_hex:
    PHA
    LSR A
    LSR A
    LSR A
    LSR A
    JSR dbg_nibble
    PLA
    AND #$0F
dbg_nibble:
    CMP #10
    BCC @digit
    ADC #'A' - 10 - 1 ; Carry is set here.
    STA DEBUG_PORT
    RTS
@digit:
    ADC #'0'          ; Carry is clear here.
    STA DEBUG_PORT
    RTS

dbg_newline:
    LDA #$0A
    STA DEBUG_PORT
    RTS
