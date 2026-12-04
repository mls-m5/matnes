; Rostbit: PPU helpers.
; Copyright (c) Mattias Lasersköld. All rights reserved.

; Wait for the next NMI.
wait_frame:
    LDA frame
@wait:
    CMP frame
    BEQ @wait
    RTS

render_off:
    JSR wait_frame
    LDA #0
    STA PPUMASK
    RTS

render_on:
    JSR wait_frame
    LDA scroll_ctrl
    STA PPUCTRL
    LDA cam_lo
    STA PPUSCROLL
    LDA #0
    STA PPUSCROLL
    LDA #MASK_ON
    STA PPUMASK
    RTS

hide_sprites:
    LDA #$FF
    LDX #0
@loop:
    STA OAM,X
    INX
    BNE @loop
    RTS

load_palette:
    LDA #$3F
    STA PPUADDR
    LDA #$00
    STA PPUADDR
    LDX #0
@loop:
    LDA palette,X
    STA PPUDATA
    INX
    CPX #32
    BNE @loop
    RTS

; Both nametables and their attribute tables, rendering off.
clear_nametables:
    LDA #$20
    STA PPUADDR
    LDA #$00
    STA PPUADDR
    LDY #8
    LDX #0
@loop:
    STA PPUDATA
    INX
    BNE @loop
    DEY
    BNE @loop
    LDX #0
@shadow:
    STA ATTRSHADOW,X
    INX
    CPX #128
    BNE @shadow
    RTS

; ptr0 -> record: PPU address (high, low), ASCII text, 0. Font tile = ASCII - $20.
draw_text:
    LDY #0
    LDA (ptr0),Y
    STA PPUADDR
    INY
    LDA (ptr0),Y
    STA PPUADDR
    INY
@loop:
    LDA (ptr0),Y
    BEQ @done
    SEC
    SBC #$20
    STA PPUDATA
    INY
    BNE @loop
@done:
    RTS

palette:
    .byte $0F, $07, $17, $27 ; 0 rock
    .byte $0F, $07, $1A, $2A ; 1 moss
    .byte $0F, $01, $11, $21 ; 2 metal
    .byte $0F, $06, $27, $30 ; 3 lamps and text
    .byte $0F, $00, $27, $38 ; Bitt
    .byte $0F, $00, $10, $30 ; Grey: charge blink, hit flash, unlit lamp
    .byte $0F, $16, $27, $38 ; Warm: shots, items, HUD, explosions
    .byte $0F, $0C, $1C, $38 ; Enemies and their bullets
