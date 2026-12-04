; SPDX-License-Identifier: CC0-1.0
; TROM background: original matnes test program (NROM, CHR-ROM, horizontal
; mirroring). Shows tiles, attributes and nametables: four 16x16-tile
; quadrants, each drawn with its own background palette chosen by the
; attribute table, with a label and a solid stripe of colours 1-3.
; Self-checks (blargg protocol, text at $6004, debug port):
;   2: nametable bytes read back through the buffered $2007
;   3: PPUCTRL bit 2 steps the VRAM address by 32 (a column)
;   4: horizontal mirroring: $2400 shows $2000, $2C00 shows $2800
;   5: attribute bytes read back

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

; Check 2: write $2100-$210F, read back (first read is the stale buffer).
    LDA #2
    STA TROM_TMP+1
    LDA #$21
    STA TROM_PPUADDR
    LDA #$00
    STA TROM_PPUADDR
    LDX #0
@write:
    TXA
    EOR #$A5
    STA TROM_PPUDATA
    INX
    CPX #16
    BNE @write
    JSR point_2100
    LDA TROM_PPUDATA
    LDX #0
@read:
    LDA TROM_PPUDATA
    STA $10
    TXA
    EOR #$A5
    CMP $10
    BNE fail_near
    INX
    CPX #16
    BNE @read

; Check 3: with +32 steps, two writes land in one column.
    LDA #3
    STA TROM_TMP+1
    LDA #%00000100
    STA TROM_PPUCTRL
    LDA #$21
    STA TROM_PPUADDR
    LDA #$80
    STA TROM_PPUADDR
    LDA #$11
    STA TROM_PPUDATA
    LDA #$22
    STA TROM_PPUDATA
    LDA #0
    STA TROM_PPUCTRL
    LDA #$21
    STA TROM_PPUADDR
    LDA #$A0                 ; $21A0 = $2180 + 32.
    STA TROM_PPUADDR
    LDA TROM_PPUDATA
    LDA TROM_PPUDATA
    CMP #$22
    BNE fail_near

; Check 4: horizontal mirroring.
    LDA #4
    STA TROM_TMP+1
    JMP check4
fail_near:
    JMP fail
check4:
    LDA #$20
    STA TROM_PPUADDR
    LDA #$40
    STA TROM_PPUADDR
    LDA #$5A
    STA TROM_PPUDATA
    LDA #$28
    STA TROM_PPUADDR
    LDA #$40
    STA TROM_PPUADDR
    LDA #$C3
    STA TROM_PPUDATA
    LDA #$24
    STA TROM_PPUADDR
    LDA #$40
    STA TROM_PPUADDR
    LDA TROM_PPUDATA
    LDA TROM_PPUDATA
    CMP #$5A
    BNE fail
    LDA #$2C
    STA TROM_PPUADDR
    LDA #$40
    STA TROM_PPUADDR
    LDA TROM_PPUDATA
    LDA TROM_PPUDATA
    CMP #$C3
    BNE fail

; Check 5 comes with the screen: draw it, then read the attributes back.
    JSR trom_clear
    LDA #<palettes
    LDX #>palettes
    JSR trom_palette
    JSR draw_quadrants
    LDA #<labels
    LDX #>labels
    JSR trom_text
    LDA #5
    STA TROM_TMP+1
    LDA #$23
    STA TROM_PPUADDR
    LDA #$C0
    STA TROM_PPUADDR
    LDA TROM_PPUDATA
    LDX #0
@attributes:
    LDA TROM_PPUDATA
    STA $10
    JSR attribute_for
    CMP $10
    BNE fail
    INX
    CPX #64
    BNE @attributes
    LDA #0
    JSR trom_result
    JMP show
fail:
    LDA TROM_TMP+1
    JSR trom_result
    JSR trom_clear

show:
    LDA #%10000000
    STA TROM_PPUCTRL
    LDA #0
    STA TROM_PPUSCROLL
    STA TROM_PPUSCROLL
    LDA #%00001010
    STA TROM_PPUMASK
idle:
    JMP idle

point_2100:
    LDA #$21
    STA TROM_PPUADDR
    LDA #$00
    STA TROM_PPUADDR
    RTS

; X = attribute byte index 0..63 -> A = its palette byte: quadrant
; (left/right half, top/bottom half) picks palettes 0, 1, 2, 3.
attribute_for:
    TXA
    AND #$07
    CMP #4
    LDA #$00
    BCC @left
    LDA #$55
@left:
    STA $11
    CPX #32
    BCC @top
    LDA $11
    ORA #$AA
    RTS
@top:
    LDA $11
    RTS

; Attributes from attribute_for, then a stripe of tiles 64-66 in each quadrant.
draw_quadrants:
    LDA #$23
    STA TROM_PPUADDR
    LDA #$C0
    STA TROM_PPUADDR
    LDX #0
@attributes:
    JSR attribute_for
    STA TROM_PPUDATA
    INX
    CPX #64
    BNE @attributes
    LDY #0
@stripe:
    LDA stripe_high,Y
    STA TROM_PPUADDR
    LDA stripe_low,Y
    STA TROM_PPUADDR
    LDX #0
@tiles:
    TXA
    LSR A
    LSR A
    AND #$03
    BEQ @blank
    CLC
    ADC #63
    JMP @put
@blank:
    LDA #0
@put:
    STA TROM_PPUDATA
    INX
    CPX #16
    BNE @tiles
    INY
    CPY #4
    BNE @stripe
    RTS

stripe_high:
    .byte $21, $21, $23, $23
stripe_low:
    .byte $00, $10, $00, $10
nmi:
    INC TROM_NMI
irq:
    RTI

title:
    .byte "background\n", 0
palettes:
    .byte $0F, $16, $27, $30, $0F, $1A, $2A, $30, $0F, $12, $22, $30, $0F, $14, $24, $30
    .byte $0F, $0F, $0F, $0F, $0F, $0F, $0F, $0F, $0F, $0F, $0F, $0F, $0F, $0F, $0F, $0F
labels:
    .byte $20, $82
    .ascii "PALETTE 0"
    .byte 0
    .byte $20, $92
    .ascii "PALETTE 1"
    .byte 0
    .byte $22, $02
    .ascii "PALETTE 2"
    .byte 0
    .byte $22, $12
    .ascii "PALETTE 3"
    .byte 0
    .byte $20, $C2
    .ascii "TILES"
    .byte 0
    .byte $20, $D2
    .ascii "ATTRIBUTES"
    .byte 0
    .byte $22, $42
    .ascii "NAMETABLE"
    .byte 0
    .byte $22, $52
    .ascii "MIRRORING"
    .byte 0
    .byte 0

.segment "CHR"
.org $0000
.incbin "font.chr"
.org $0400                   ; Tiles 64-66: solid colours 1, 2, 3.
.res 8, $FF
.res 8, $00
.res 8, $00
.res 8, $FF
.res 16, $FF
.segment "CODE"

.org $FFFA
.word nmi, reset, irq
