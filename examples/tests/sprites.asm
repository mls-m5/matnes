; SPDX-License-Identifier: CC0-1.0
; TROM sprites: original matnes test program (NROM, CHR-ROM).
; Page A (8x8 sprites) and page B (8x16) alternate every 60 frames:
;   row 1: an arrow normal, flipped horizontally, vertically and both
;   row 2: one sprite in front of and one behind a background block
;   row 3: nine sprites on one line: only the first eight are drawn
; Self-checks (blargg protocol, text at $6004, debug port):
;   2: $2002 bit 5 (sprite overflow) is set with nine sprites on a line
;   3: it is clear with eight

OAM = $0200
PAGE = $10
TIMER = $11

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
    LDA #<palettes
    LDX #>palettes
    JSR trom_palette

; Check 2: nine sprites on line 100 set the overflow flag.
    LDA #2
    STA TROM_TMP+1
    LDA #9
    JSR line_of_sprites
    JSR show_two_frames
    LDA TROM_PPUSTATUS
    AND #$20
    BEQ fail
; Check 3: eight do not.
    LDA #3
    STA TROM_TMP+1
    LDA #8
    JSR line_of_sprites
    JSR show_two_frames
    LDA TROM_PPUSTATUS
    AND #$20
    BNE fail
    LDA #0
    JSR trom_result
    JMP show
fail:
    LDA TROM_TMP+1
    JSR trom_result

show:
    LDA #0
    STA TROM_PPUMASK
    STA PAGE
    STA TIMER
    JSR trom_clear
    LDA #<labels
    LDX #>labels
    JSR trom_text
    LDA #$21                 ; Priority block: two solid tiles at row 10.
    STA TROM_PPUADDR
    LDA #$46
    STA TROM_PPUADDR
    LDA #66
    STA TROM_PPUDATA
    STA TROM_PPUDATA
    STA TROM_PPUDATA
    JSR load_page
    LDA #%10001000
    STA TROM_PPUCTRL
    LDA #0
    STA TROM_PPUSCROLL
    STA TROM_PPUSCROLL
    LDA #%00011110
    STA TROM_PPUMASK
idle:
    JMP idle

; A = count of sprites placed 16 px apart on line 100; others hidden.
line_of_sprites:
    STA $12
    LDX #0
    LDA #$FF
@hide:
    STA OAM,X
    INX
    BNE @hide
    LDX #0
    LDY #0
@place:
    LDA #99
    STA OAM,X
    LDA #1
    STA OAM+1,X
    LDA #0
    STA OAM+2,X
    TYA
    ASL A
    ASL A
    ASL A
    ASL A
    CLC
    ADC #16
    STA OAM+3,X
    INX
    INX
    INX
    INX
    INY
    CPY $12
    BNE @place
    RTS

; Renders two frames with the current OAM, then waits in vblank (rendering
; off) so $2002 holds the last frame's flags.
show_two_frames:
    LDA #%10001000
    STA TROM_PPUCTRL
    LDA #%00010000           ; Sprites only.
    STA TROM_PPUMASK
    JSR trom_wait_nmi
    JSR trom_wait_nmi
    LDA #0
    STA TROM_PPUMASK
    STA TROM_PPUCTRL
    RTS

; Copies the OAM image for PAGE (0: 8x8, 1: 8x16).
load_page:
    LDX #0
    LDA PAGE
    BNE @tall
@small:
    LDA oam_small,X
    STA OAM,X
    INX
    CPX #oam_small_end - oam_small
    BNE @small
    JMP @hide
@tall:
    LDA oam_tall,X
    STA OAM,X
    INX
    CPX #oam_tall_end - oam_tall
    BNE @tall
@hide:
    LDA #$FF
@rest:
    STA OAM,X
    INX
    BNE @rest
    RTS

nmi:
    PHA
    TXA
    PHA
    INC TROM_NMI
    LDA #0
    STA $2003
    LDA #>OAM
    STA $4014
    INC TIMER
    LDA TIMER
    CMP #60
    BNE @control
    LDA #0
    STA TIMER
    LDA PAGE
    EOR #1
    STA PAGE
    JSR load_page
@control:
    LDA PAGE
    BEQ @eight
    LDA #%10101000           ; 8x16 sprites.
    BNE @set
@eight:
    LDA #%10001000           ; 8x8 sprites from $1000.
@set:
    STA TROM_PPUCTRL
    LDA #0
    STA TROM_PPUSCROLL
    STA TROM_PPUSCROLL
    PLA
    TAX
    PLA
irq:
    RTI

title:
    .byte "sprites\n", 0
palettes:
    .byte $0F, $00, $10, $30, $0F, $00, $10, $30, $0F, $00, $10, $30, $0F, $00, $10, $30
    .byte $0F, $16, $27, $30, $0F, $1A, $2A, $30, $0F, $12, $22, $30, $0F, $14, $24, $30
labels:
    .byte $20, $64
    .ascii "NORMAL  H  V  HV FLIP"
    .byte 0
    .byte $21, $04
    .ascii "FRONT BEHIND"
    .byte 0
    .byte $21, $C4
    .ascii "NINE ON A LINE: EIGHT SHOWN"
    .byte 0
    .byte $22, $84
    .ascii "8X8 AND 8X16 PAGES ALTERNATE"
    .byte 0
    .byte 0
; Page A (8x8, table 1): arrows, priority pair, nine on a line.
oam_small:
    .byte 39, $00, $00, 32
    .byte 39, $00, $41, 64
    .byte 39, $00, $82, 88
    .byte 39, $00, $C3, 112
    .byte 79, $01, $00, 44       ; In front of the block (x 48..71) ...
    .byte 79, $01, $20, 68       ; ... and behind it: only x 72..75 shows.
    .byte 127, $01, $01, 16
    .byte 127, $01, $01, 32
    .byte 127, $01, $01, 48
    .byte 127, $01, $01, 64
    .byte 127, $01, $01, 80
    .byte 127, $01, $01, 96
    .byte 127, $01, $01, 112
    .byte 127, $01, $01, 128
    .byte 127, $01, $02, 144     ; Ninth: dropped.
oam_small_end:
; Page B (8x16: tile $03 = table 1, tiles $02/$03).
oam_tall:
    .byte 35, $03, $00, 32
    .byte 35, $03, $41, 64
    .byte 35, $03, $82, 88
    .byte 35, $03, $C3, 112
    .byte 75, $03, $00, 44
    .byte 75, $03, $20, 68
    .byte 123, $03, $01, 16
    .byte 123, $03, $01, 32
    .byte 123, $03, $01, 48
    .byte 123, $03, $01, 64
    .byte 123, $03, $01, 80
    .byte 123, $03, $01, 96
    .byte 123, $03, $01, 112
    .byte 123, $03, $01, 128
    .byte 123, $03, $02, 144
oam_tall_end:

.segment "CHR"
.org $0000
.incbin "font.chr"
.org $0420                   ; Tile 66: solid colour 3 (priority block).
.res 16, $FF
.org $1000                   ; Sprite tiles: arrow, square, tall top/bottom.
.byte %10000000, %00110000, %00111000, %11111100, %11111110, %11111100, %00111000, %00110000
.byte %10000000, %00000000, %00000000, %00000000, %11111110, %00000000, %00000000, %00000000
.byte $7E, $7E, $7E, $7E, $7E, $7E, $7E, $00
.byte $00, $00, $00, $00, $00, $00, $00, $00
.byte %10000000, %00110000, %00111000, %11111100, %11111110, %11111100, %00111000, %00110000
.byte %10000000, %00000000, %00000000, %00000000, %11111110, %00000000, %00000000, %00000000
.byte $FF, $81, $BD, $A5, $A5, $BD, $81, $FF
.byte $00, $7E, $42, $5A, $5A, $42, $7E, $00
.segment "CODE"

.org $FFFA
.word nmi, reset, irq
