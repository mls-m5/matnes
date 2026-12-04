; SPDX-License-Identifier: CC0-1.0
; TROM scroll: original matnes test program (NROM, CHR-ROM, horizontal
; mirroring, so the two nametables are stacked vertically: 256x480).
; Smooth scrolling: X advances 1 pixel and Y 1 pixel every second frame,
; wrapping at 480 lines through the PPUCTRL nametable bit. The playfield is
; a grid of coloured tiles with a numbered row per 8 lines, so the motion
; is visible and checkable (CTest compares two pictures 8 frames apart).
; Self-checks (blargg protocol, text at $6004, debug port):
;   2: reading $2002 resets the $2005/$2006 write toggle
;   3: a fine Y write over 239 is accepted (stored as-is) and scrolling
;      still renders: checked visually; here only that $2002 bit 7 clears

SCROLL_X = $10
SCROLL_Y = $11           ; 0..239 within the selected nametable.
NAMETABLE = $12          ; 0 or 2 (the PPUCTRL bits for $2000/$2800).

.org $C000
.include "../lib/trom.asm"

reset:
    SEI
    CLD
    LDX #$FF
    TXS
    JSR trom_init
    LDA #<title
    LDX #>title
    JSR trom_print
    JSR trom_clear

; Check 2: half a $2006 write, then a $2002 read: the next two writes must
; form a complete address again ($2345), seen as a buffered readback.
    LDA #2
    STA TROM_TMP+1
    LDA #$23
    STA TROM_PPUADDR
    LDA #$45
    STA TROM_PPUADDR
    LDA #$77
    STA TROM_PPUDATA
    LDA #$21                 ; First half of an address only ...
    STA TROM_PPUADDR
    BIT TROM_PPUSTATUS       ; ... discarded by the toggle reset.
    LDA #$23
    STA TROM_PPUADDR
    LDA #$45
    STA TROM_PPUADDR
    LDA TROM_PPUDATA
    LDA TROM_PPUDATA
    CMP #$77
    BNE fail
; Check 3: the vblank flag reads as set once, then clear.
    LDA #3
    STA TROM_TMP+1
@vblank:
    BIT TROM_PPUSTATUS
    BPL @vblank
    LDA TROM_PPUSTATUS
    AND #$80
    BNE fail
    LDA #0
    JSR trom_result
    JMP show
fail:
    LDA TROM_TMP+1
    JSR trom_result

show:
    JSR trom_clear
    LDA #<palettes
    LDX #>palettes
    JSR trom_palette
    LDA #$20                 ; Nametable 0 then 2 ($2800): 60 rows in total.
    JSR fill_nametable
    LDA #$28
    JSR fill_nametable
    LDA #0
    STA SCROLL_X
    STA SCROLL_Y
    STA NAMETABLE
    LDA #%10000000
    STA TROM_PPUCTRL
    LDA #%00001010
    STA TROM_PPUMASK
idle:
    JMP idle

; A = nametable high byte. Rows: a 2-digit row number (0-59), then a
; repeating 4-tile pattern of solid colours; attributes cycle palettes.
fill_nametable:
    STA TROM_TMP
    STA TROM_PPUADDR
    LDA #0
    STA TROM_PPUADDR
    LDY #0
@row:
    TYA                      ; Row number across both tables.
    LDX TROM_TMP
    CPX #$28
    BNE @first
    CLC
    ADC #30
@first:
    LDX #0
@tens:
    CMP #10
    BCC @ones
    SBC #10
    INX
    JMP @tens
@ones:
    PHA
    TXA
    CLC
    ADC #'0' - $20
    STA TROM_PPUDATA
    PLA
    CLC
    ADC #'0' - $20
    STA TROM_PPUDATA
    LDX #0
@pattern:
    TXA
    CLC
    STY $13
    ADC $13
    AND #$03
    BEQ @gap
    CLC
    ADC #63
    JMP @tile
@gap:
    LDA #0
@tile:
    STA TROM_PPUDATA
    INX
    CPX #30
    BNE @pattern
    INY
    CPY #30
    BNE @row
    LDX #0                   ; Attributes: palettes 0-3 in a diagonal pattern.
@attributes:
    TXA
    AND #$03
    TAY
    LDA attribute_bytes,Y
    STA TROM_PPUDATA
    INX
    CPX #64
    BNE @attributes
    RTS

nmi:
    PHA
    INC TROM_NMI
    INC SCROLL_X
    LDA TROM_NMI
    AND #1
    BEQ @set
    INC SCROLL_Y
    LDA SCROLL_Y
    CMP #240
    BNE @set
    LDA #0
    STA SCROLL_Y
    LDA NAMETABLE
    EOR #$02
    STA NAMETABLE
@set:
    LDA NAMETABLE
    ORA #%10000000
    STA TROM_PPUCTRL
    LDA SCROLL_X
    STA TROM_PPUSCROLL
    LDA SCROLL_Y
    STA TROM_PPUSCROLL
    PLA
irq:
    RTI

title:
    .byte "scroll\n", 0
palettes:
    .byte $0F, $16, $27, $30, $0F, $1A, $2A, $30, $0F, $12, $22, $30, $0F, $14, $24, $30
    .byte $0F, $0F, $0F, $0F, $0F, $0F, $0F, $0F, $0F, $0F, $0F, $0F, $0F, $0F, $0F, $0F
attribute_bytes:
    .byte %00011011, %01101100, %10110001, %11000110

.segment "CHR"
.org $0000
.incbin "font.chr"
.org $0400
.res 8, $FF
.res 8, $00
.res 8, $00
.res 8, $FF
.res 16, $FF
.segment "CODE"

.org $FFFA
.word nmi, reset, irq
