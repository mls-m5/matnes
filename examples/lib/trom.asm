; SPDX-License-Identifier: CC0-1.0
; Shared helpers for the matnes TROM test programs (NROM, CHR-ROM font in
; pattern table 0 from examples/tests/font.chr: tile = ASCII - $20).
;
; Use: SEI / CLD / LDX #$FF / TXS, then JSR trom_init (rendering off, APU
; frame IRQ off, blargg RAM protocol "running", two vblanks waited). The
; program's NMI handler must INC TROM_NMI. Zero page $E0-$EF belongs to
; these routines.

TROM_PPUCTRL = $2000
TROM_PPUMASK = $2001
TROM_PPUSTATUS = $2002
TROM_PPUSCROLL = $2005
TROM_PPUADDR = $2006
TROM_PPUDATA = $2007
TROM_DEBUG = $401B

TROM_PTR = $E0           ; 2 bytes.
TROM_NMI = $E2           ; Incremented by the program's NMI handler.
TROM_OUT = $E3          ; Write index into the $6004 result text.
TROM_TMP = $E4

trom_init:
    LDA #$40
    STA $4017
    LDA #0
    STA TROM_PPUCTRL
    STA TROM_PPUMASK
    STA TROM_OUT
    STA TROM_NMI
    STA $6004
    LDA #$80
    STA $6000
    LDA #$DE
    STA $6001
    LDA #$B0
    STA $6002
    LDA #$61
    STA $6003
    BIT TROM_PPUSTATUS
@vblank1:
    BIT TROM_PPUSTATUS
    BPL @vblank1
@vblank2:
    BIT TROM_PPUSTATUS
    BPL @vblank2
    RTS

; Appends the zero-terminated string at A (low) / X (high) to the result
; text at $6004 and the debug port.
trom_print:
    STA TROM_PTR
    STX TROM_PTR+1
    LDY #0
@next:
    LDA (TROM_PTR),Y
    BEQ @end
    STY TROM_TMP
    LDY TROM_OUT
    STA $6004,Y
    STA TROM_DEBUG
    INC TROM_OUT
    LDY TROM_TMP
    INY
    BNE @next
@end:
    LDY TROM_OUT
    LDA #0
    STA $6004,Y
    RTS

; A = status (0 passed, else the failing check). Prints "Passed"/"Failed"
; after the text so far and stores the status last.
trom_result:
    PHA
    CMP #0
    BNE @failed
    LDA #<trom_passed
    LDX #>trom_passed
    JSR trom_print
    JMP @store
@failed:
    LDA #<trom_failed
    LDX #>trom_failed
    JSR trom_print
@store:
    PLA
    STA $6000
    RTS

; Rendering off: zero both nametables and their attribute tables.
trom_clear:
    LDA #$20
    STA TROM_PPUADDR
    LDA #$00
    STA TROM_PPUADDR
    TAY
    LDX #8
@loop:
    STA TROM_PPUDATA
    INY
    BNE @loop
    DEX
    BNE @loop
    RTS

; Rendering off: 32 palette bytes from A (low) / X (high).
trom_palette:
    STA TROM_PTR
    STX TROM_PTR+1
    LDA #$3F
    STA TROM_PPUADDR
    LDA #$00
    STA TROM_PPUADDR
    LDY #0
@loop:
    LDA (TROM_PTR),Y
    STA TROM_PPUDATA
    INY
    CPY #32
    BNE @loop
    RTS

; Rendering off: text records at A (low) / X (high): PPU address high, low,
; ASCII text, 0; a high byte of 0 ends the list.
trom_text:
    STA TROM_PTR
    STX TROM_PTR+1
    LDY #0
@record:
    LDA (TROM_PTR),Y
    BEQ @end
    STA TROM_PPUADDR
    INY
    LDA (TROM_PTR),Y
    STA TROM_PPUADDR
    INY
@char:
    LDA (TROM_PTR),Y
    INY
    BNE @same_page
    INC TROM_PTR+1
@same_page:
    CMP #0
    BEQ @record
    SEC
    SBC #$20
    STA TROM_PPUDATA
    JMP @char
@end:
    RTS

; Waits for the next NMI (the program's handler increments TROM_NMI).
trom_wait_nmi:
    LDA TROM_NMI
@wait:
    CMP TROM_NMI
    BEQ @wait
    RTS

trom_passed:
    .byte "\nPassed\n", 0
trom_failed:
    .byte "\nFailed\n", 0
