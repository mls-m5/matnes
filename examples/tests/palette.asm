; SPDX-License-Identifier: CC0-1.0
; TROM palette: original matnes test program (NROM, CHR-ROM).
; Shows all 64 NES colours as a grid, one luma row of 16 hues per page; the
; page advances every 120 frames (rows $0x, $1x, $2x, $3x). Squares 1-12 are
; background colours (palette picked by attributes); squares 0 and 13-15
; are 8x16 sprites. The backdrop stays black.
; Self-checks (blargg protocol, text at $6004, debug port):
;   2: palette RAM reads back all 32 written values through $2007
;   3: $3F10/$3F14 mirror $3F00/$3F04
;   4: $3F20 mirrors $3F00

PAGE = $10
TIMER = $11
OAM = $0200
GRID_ADDRESS = $2000 + 12 * 32   ; Tile row 12 (y = 96).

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

; Check 2: write $3F00-$3F1F with v(i) = (2i + $11) AND $3F, read all back.
; $3F10/14/18/1C overwrite $3F00/04/08/0C, so those cells hold v(i + 16).
    LDA #2
    STA TROM_TMP+1
    LDA #$3F
    STA TROM_PPUADDR
    LDA #$00
    STA TROM_PPUADDR
    LDX #0
@write:
    TXA
    ASL A
    CLC
    ADC #$11
    AND #$3F
    STA TROM_PPUDATA
    INX
    CPX #32
    BNE @write
    LDA #$3F
    STA TROM_PPUADDR
    LDA #$00
    STA TROM_PPUADDR
    LDX #0
@read:
    LDA TROM_PPUDATA
    AND #$3F
    STA $12
    TXA
    AND #$03
    BNE @plain
    TXA
    ORA #$10
    JMP @expect
@plain:
    TXA
@expect:
    ASL A
    CLC
    ADC #$11
    AND #$3F
    CMP $12
    BNE fail
    INX
    CPX #32
    BNE @read
; Check 3: $3F10 and $3F14 are the same cells as $3F00 and $3F04.
    LDA #3
    STA TROM_TMP+1
    LDA #$3F
    STA TROM_PPUADDR
    LDA #$10
    STA TROM_PPUADDR
    LDA #$2A
    STA TROM_PPUDATA
    LDA #$3F
    STA TROM_PPUADDR
    LDA #$00
    STA TROM_PPUADDR
    LDA TROM_PPUDATA
    AND #$3F
    CMP #$2A
    BNE fail
    LDA #$3F
    STA TROM_PPUADDR
    LDA #$04
    STA TROM_PPUADDR
    LDA #$15
    STA TROM_PPUDATA
    LDA #$3F
    STA TROM_PPUADDR
    LDA #$14
    STA TROM_PPUADDR
    LDA TROM_PPUDATA
    AND #$3F
    CMP #$15
    BNE fail
; Check 4: $3F20 is $3F00 again.
    LDA #4
    STA TROM_TMP+1
    LDA #$3F
    STA TROM_PPUADDR
    LDA #$20
    STA TROM_PPUADDR
    LDA TROM_PPUDATA
    AND #$3F
    CMP #$2A
    BNE fail
    LDA #0
    JSR trom_result
    JMP show
fail:
    LDA TROM_TMP+1
    JSR trom_result

; --- The colour grid ------------------------------------------------------------
show:
    JSR trom_clear
    LDA #<labels
    LDX #>labels
    JSR trom_text
    LDA #>GRID_ADDRESS           ; Squares 1-12: background tiles 64-66 (colours 1-3).
    STA TROM_PPUADDR
    LDA #<GRID_ADDRESS
    STA TROM_PPUADDR
    JSR grid_row
    LDA #>(GRID_ADDRESS + 32)
    STA TROM_PPUADDR
    LDA #<(GRID_ADDRESS + 32)
    STA TROM_PPUADDR
    JSR grid_row
    LDA #$23                 ; Attribute row 3: top quadrants pick palettes.
    STA TROM_PPUADDR
    LDA #$D8
    STA TROM_PPUADDR
    LDX #0
@attributes:
    LDA grid_attributes,X
    STA TROM_PPUDATA
    INX
    CPX #8
    BNE @attributes
    LDX #0                   ; Sprites: squares 13-15 as two 8x16 sprites each.
@sprites:
    LDA sprite_data,X
    STA OAM,X
    INX
    CPX #32
    BNE @sprites
    LDA #$FF
@hide:
    STA OAM,X
    INX
    BNE @hide
    LDA #0
    STA PAGE
    STA TIMER
    JSR load_page
    LDA #%10100000           ; NMI, 8x16 sprites.
    STA TROM_PPUCTRL
    LDA #0
    STA TROM_PPUSCROLL
    STA TROM_PPUSCROLL
    LDA #%00011110
    STA TROM_PPUMASK
idle:
    JMP idle

; 32 tiles: square 0 blank, then squares 1-12 as two tiles of colour 1,2,3.
grid_row:
    LDA #0
    STA TROM_PPUDATA
    STA TROM_PPUDATA
    LDY #4
@palette:
    LDX #64
@colour:
    STX TROM_PPUDATA
    STX TROM_PPUDATA
    INX
    CPX #67
    BNE @colour
    DEY
    BNE @palette
    LDA #0
    LDX #6
@rest:
    STA TROM_PPUDATA
    DEX
    BNE @rest
    RTS

; Palette for PAGE p: backdrop $p0, BG palettes $p1-$pC, sprite palette 0
; $pD-$pF; then the "ROW p" digit.
load_page:
    LDA #$3F
    STA TROM_PPUADDR
    LDA #$00
    STA TROM_PPUADDR
    LDA PAGE
    ASL A
    ASL A
    ASL A
    ASL A
    STA TROM_TMP
    LDX #0
@entries:
    JSR hue_for_entry
    INX
    CPX #24
    BNE @entries
    LDA #$20
    STA TROM_PPUADDR
    LDA #$93
    STA TROM_PPUADDR
    LDA PAGE
    CLC
    ADC #'0' - $20
    STA TROM_PPUDATA
    RTS

; X = palette entry -> writes $pH with H = hue_of_entry[X] ($FF: black).
hue_for_entry:
    LDA hue_of_entry,X
    CMP #$FF
    BEQ @black
    ORA TROM_TMP
    STA TROM_PPUDATA
    RTS
@black:
    LDA #$0F
    STA TROM_PPUDATA
    RTS

nmi:
    PHA
    TXA
    PHA
    TYA
    PHA
    INC TROM_NMI
    LDA #0
    STA $2003
    LDA #>OAM
    STA $4014
    INC TIMER
    LDA TIMER
    CMP #120
    BNE @scroll
    LDA #0
    STA TIMER
    LDA PAGE
    CLC
    ADC #1
    AND #3
    STA PAGE
    JSR load_page
@scroll:
    LDA #0
    STA TROM_PPUSCROLL
    STA TROM_PPUSCROLL
    PLA
    TAY
    PLA
    TAX
    PLA
irq:
    RTI

title:
    .byte "palette\n", 0
; Hue of palette entries $3F00-$3F17 ($FF = black backdrop): BG palettes
; hold hues 1-3, 4-6, 7-9, A-C; sprite palette 0 = 0, D, E; palette 1 = F.
hue_of_entry:
    .byte $FF, $01, $02, $03, $FF, $04, $05, $06, $FF, $07, $08, $09, $FF, $0A, $0B, $0C
    .byte $FF, $00, $0D, $0E, $FF, $0F, $0F, $0F
; Attribute row 3, top quadrants: squares 2j (bits 0-1) and 2j+1 (bits 2-3).
grid_attributes:
    .byte %0000, %0000, %0101, %1001, %1010, %1111, %0011, %0000
labels:
    .byte $20, $84
    .ascii "64 COLOURS: ROW  "
    .byte 0
    .byte $20, $C4
    .ascii "HUE 0 . . . . . . . . . . F"
    .byte 0
    .byte $22, $24
    .ascii "BG HUES 1-C, SPRITES 0 D E F"
    .byte 0
    .byte 0
; Squares 0 and 13-15: 8x16 sprites (tiles $41/$43/$45 = table 1, colours
; 1-3): hue 0, D, E with palette 0 and hue F with palette 1. Eight on a line.
sprite_data:
    .byte 95, $41, 0, 0
    .byte 95, $41, 0, 8
    .byte 95, $43, 0, 208
    .byte 95, $43, 0, 216
    .byte 95, $45, 0, 224
    .byte 95, $45, 0, 232
    .byte 95, $41, 1, 240
    .byte 95, $41, 1, 248

.segment "CHR"
.org $0000
.incbin "font.chr"
.org $0400                   ; Tiles 64-66: solid colours 1, 2, 3.
.res 8, $FF
.res 8, $00
.res 8, $00
.res 8, $FF
.res 8, $FF
.res 8, $FF
.org $1400                   ; Sprite tiles $40-$45: 8x16 pairs, colours 1-3.
.res 8, $FF
.res 8, $00
.res 8, $FF
.res 8, $00
.res 8, $00
.res 8, $FF
.res 8, $00
.res 8, $FF
.res 32, $FF
.segment "CODE"

.org $FFFA
.word nmi, reset, irq
