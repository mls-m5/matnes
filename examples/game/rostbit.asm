; Rostbit - a small original platformer for the NES, built with matnes-asm.
; Copyright (c) Mattias Lasersköld. All rights reserved.
;
; NROM-256 (32 KiB PRG at $8000, 8 KiB CHR-ROM from art/rostbit.png),
; vertical mirroring for horizontal scrolling. Build (CMake does this):
;   matnes-png2chr art/rostbit.png -o rostbit.chr
;   matnes-asm rostbit.asm -o rostbit.nes --nrom 256 --chr rostbit.chr \
;              --mirroring vertical --symbols rostbit.sym
; With `matnes-check ... --debug-port` the game reports events (TITLE, DEMO,
; JUMP, LAND, PIT, END) on stderr.

; --- Hardware -----------------------------------------------------------
PPUCTRL = $2000
PPUMASK = $2001
PPUSTATUS = $2002
OAMADDR = $2003
PPUSCROLL = $2005
PPUADDR = $2006
PPUDATA = $2007
DMC_FREQ = $4010
OAMDMA = $4014
JOY1 = $4016
APU_FRAME = $4017

BTN_A = $80
BTN_B = $40
BTN_SELECT = $20
BTN_START = $10
BTN_UP = $08
BTN_DOWN = $04
BTN_LEFT = $02
BTN_RIGHT = $01

CTRL_BASE = %10001000 ; NMI on, sprites from $1000, background from $0000.
CTRL_INC32 = %00000100
MASK_ON = %00011110   ; Background and sprites, including the left 8 pixels.

; --- RAM ---------------------------------------------------------------
tmp0 = $00
tmp1 = $01
tmp2 = $02
tmp3 = $03
ptr0 = $04            ; 2 bytes
ptr1 = $06            ; 2 bytes
probe_x_lo = $08
probe_x_hi = $09

frame = $10
nmi_ready = $11
state = $12           ; 0 title, 1 playing
buttons = $13
prev_buttons = $14
pressed = $15
demo_mode = $16
demo_ptr = $17        ; 2 bytes
demo_timer = $19
title_timer = $1A
demo_done = $1B

px_sub = $20          ; Player position: 24-bit X, 16-bit Y plus subpixels.
px_lo = $21
px_hi = $22
py_sub = $23
py_lo = $24
py_hi = $25
vx_lo = $26           ; Velocities in 1/256 pixel per frame, signed.
vx_hi = $27
vy_lo = $28
vy_hi = $29
on_ground = $2A
coyote = $2B
jump_buffer = $2C
facing = $2D          ; 0 right, 1 left
peak_y = $2E

cam_lo = $30
cam_hi = $31
right_col = $32       ; Next metatile column to stream on the right.
left_col = $33        ; Leftmost column present in the nametables.
col_pending = $34
col_addr_hi = $35
col_addr_lo = $36
attr_addr_hi = $37
attr_addr_lo = $38
scroll_ctrl = $39

OAM = $0200           ; Shadow OAM, copied by DMA in NMI.
COLBUF = $0300        ; 2 x 30 tiles of the column being streamed.
ATTRBUF = $0340       ; 8 attribute bytes for that column.
ATTRSHADOW = $0400    ; 2 x 64 attribute bytes (both nametables).

.org $8000

reset:
    SEI
    CLD
    LDX #$40
    STX APU_FRAME     ; No APU frame IRQ.
    LDX #$FF
    TXS
    INX
    STX PPUCTRL
    STX PPUMASK
    STX DMC_FREQ
    BIT PPUSTATUS
@vblank1:
    BIT PPUSTATUS
    BPL @vblank1
    LDA #0
@clear:
    STA $0000,X
    STA $0100,X
    STA $0300,X
    STA $0400,X
    STA $0500,X
    STA $0600,X
    STA $0700,X
    INX
    BNE @clear
    JSR hide_sprites
@vblank2:
    BIT PPUSTATUS
    BPL @vblank2
    LDA #CTRL_BASE
    STA scroll_ctrl
    STA PPUCTRL
    JSR enter_title

main_loop:
    JSR read_input
    LDA state
    BNE @play
    JSR title_update
    JMP @frame_done
@play:
    JSR game_update
@frame_done:
    LDA #1
    STA nmi_ready
@wait:
    LDA nmi_ready
    BNE @wait
    JMP main_loop

; NMI: sprite DMA, at most one streamed column, scroll. Touches the PPU only
; when the main loop has finished a frame (nmi_ready = 1).
nmi:
    PHA
    TXA
    PHA
    TYA
    PHA
    LDA nmi_ready
    BEQ @skip
    LDA #0
    STA OAMADDR
    LDA #>OAM
    STA OAMDMA
    LDA col_pending
    BEQ @scroll
    JSR upload_column
    LDA #0
    STA col_pending
@scroll:
    LDA scroll_ctrl
    STA PPUCTRL
    LDA cam_lo
    STA PPUSCROLL
    LDA #0
    STA PPUSCROLL
    STA nmi_ready
@skip:
    INC frame
    PLA
    TAY
    PLA
    TAX
    PLA
irq:
    RTI

.include "src/video.asm"
.include "src/title.asm"
.include "src/input.asm"
.include "src/level.asm"
.include "src/player.asm"
.include "src/events.asm"
.include "../lib/debug.asm"
.include "level1.inc"

.org $FFFA
.word nmi, reset, irq
