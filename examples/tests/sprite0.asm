; SPDX-License-Identifier: CC0-1.0
; TROM sprite0: original matnes test program (NROM, CHR-ROM).
; Split screen with sprite-0 hit: a fixed status bar on top; sprite 0 sits
; on a solid tile at its bottom edge (its opaque row hits on line 47). Each frame the program waits
; for the hit and then sets the horizontal scroll, so only the playfield
; below scrolls.
; Self-checks (blargg protocol, text at $6004, debug port):
;   2: sprite 0 over an opaque background pixel sets $2002 bit 6
;   3: sprite 0 over transparent background does not
;   4: the flag is clear at the start of a frame and sets on a visible line
;      (256..3071 passes of an 11-cycle polling loop from vblank)

OAM = $0200
SCROLL = $10
PASSES_LO = $11
PASSES_HI = $12
HIT_Y = 39               ; OAM Y: the sprite covers lines 40..47.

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
    JSR draw_screen
    LDX #0
    LDA #$FF
@hide:
    STA OAM,X
    INX
    BNE @hide

; Check 2: sprite 0 on the solid tile at (128, 40).
    LDA #2
    STA TROM_TMP+1
    LDA #128
    JSR place_sprite0
    JSR render_two_frames
    LDA TROM_PPUSTATUS
    AND #$40
    BEQ fail_near
; Check 3: sprite 0 over empty background at (64, 40).
    LDA #3
    STA TROM_TMP+1
    LDA #64
    JSR place_sprite0
    JSR render_two_frames
    LDA TROM_PPUSTATUS
    AND #$40
    BNE fail_near
; Check 4: from the clear at the pre-render line to the hit.
    LDA #4
    STA TROM_TMP+1
    LDA #128
    JSR place_sprite0
    JSR render_on
    JSR trom_wait_nmi
@cleared:
    BIT TROM_PPUSTATUS
    BVS @cleared
    LDX #0
    LDY #0
@poll:
    BIT TROM_PPUSTATUS       ; 4
    BVS @hit                 ; 2
    INX                      ; 2
    BNE @poll                ; 3 (this check: 11 cycles; the INY path adds 5)
    INY
    JMP @poll
@hit:
    STX PASSES_LO
    STY PASSES_HI
    LDA #0
    STA TROM_PPUMASK
    LDA PASSES_HI            ; 500..3000 passes = $01F4..$0BB8.
    CMP #$01
    BCC fail_near
    CMP #$0C
    BCS fail_near
    LDA #0
    JSR trom_result
    JMP show
fail_near:
    LDA TROM_TMP+1
    JSR trom_result

show:
    LDA #128
    JSR place_sprite0
    LDA #0
    STA SCROLL
    JSR render_on
frame:
    JSR trom_wait_nmi        ; NMI: OAM DMA and scroll 0 for the status bar.
@clear:
    BIT TROM_PPUSTATUS       ; Wait for the pre-render clear ...
    BVS @clear
@wait_hit:
    BIT TROM_PPUSTATUS       ; ... then for the hit on line 40.
    BVC @wait_hit
    LDX #12                  ; Finish the line before changing the scroll.
@delay:
    DEX
    BNE @delay
    LDA SCROLL
    STA TROM_PPUSCROLL
    LDA #0
    STA TROM_PPUSCROLL
    INC SCROLL
    JMP frame

; A = sprite 0 X; Y fixed at HIT_Y, tile 1 (solid) from table 1.
place_sprite0:
    STA OAM+3
    LDA #HIT_Y
    STA OAM
    LDA #$01
    STA OAM+1
    LDA #$00
    STA OAM+2
    RTS

render_two_frames:
    JSR render_on
    JSR trom_wait_nmi
    JSR trom_wait_nmi
    LDA #0
    STA TROM_PPUMASK
    RTS

render_on:
    LDA #%10001000
    STA TROM_PPUCTRL
    LDA #0
    STA TROM_PPUSCROLL
    STA TROM_PPUSCROLL
    LDA #%00011110
    STA TROM_PPUMASK
    RTS

; Status bar text, the solid tile under sprite 0, and a numbered playfield.
draw_screen:
    LDA #<labels
    LDX #>labels
    JSR trom_text
    LDA #$20                 ; Row 5, column 16 = line 40, x 128: solid tile.
    STA TROM_PPUADDR
    LDA #$B0
    STA TROM_PPUADDR
    LDA #66
    STA TROM_PPUDATA
    LDA #$21                 ; Rows 8..29: a pattern of tiles 64-66 and gaps.
    STA TROM_PPUADDR
    LDA #$00
    STA TROM_PPUADDR
    LDY #0
@row:
    LDX #0
@column:
    TXA
    STY $13
    CLC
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
    CPX #32
    BNE @column
    INY
    CPY #22
    BNE @row
    RTS

nmi:
    PHA
    INC TROM_NMI
    LDA #0
    STA $2003
    LDA #>OAM
    STA $4014
    LDA #%10001000
    STA TROM_PPUCTRL
    LDA #0
    STA TROM_PPUSCROLL
    STA TROM_PPUSCROLL
    PLA
irq:
    RTI

title:
    .byte "sprite0\n", 0
palettes:
    .byte $0F, $16, $27, $30, $0F, $1A, $2A, $30, $0F, $12, $22, $30, $0F, $14, $24, $30
    .byte $0F, $30, $30, $30, $0F, $0F, $0F, $0F, $0F, $0F, $0F, $0F, $0F, $0F, $0F, $0F
labels:
    .byte $20, $44
    .ascii "SPRITE 0 HIT SPLIT"
    .byte 0
    .byte $20, $84
    .ascii "THIS BAR STAYS STILL"
    .byte 0
    .byte $20, $E4
    .ascii "BELOW THE HIT: SCROLLING"
    .byte 0
    .byte 0

.segment "CHR"
.org $0000
.incbin "font.chr"
.org $0400
.res 8, $FF
.res 8, $00
.res 8, $00
.res 8, $FF
.res 16, $FF
.org $1010                   ; Sprite tile 1: only its last row is opaque, so
.res 7, $00                  ; the hit (and the split) falls on line 47, the
.byte $FF                    ; status bar's last line.
.res 8, $00
.segment "CODE"

.org $FFFA
.word nmi, reset, irq
