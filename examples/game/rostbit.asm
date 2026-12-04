; Rostbit - a small original platformer for the NES, built with matnes-asm.
; Copyright (c) Mattias Lasersköld. All rights reserved.
;
; NROM-256 (32 KiB PRG at $8000, 8 KiB CHR-ROM from art/rostbit.png),
; vertical mirroring for horizontal scrolling. Build (CMake does this):
;   matnes-png2chr art/rostbit.png -o rostbit.chr
;   matnes-asm rostbit.asm -o rostbit.nes --nrom 256 --chr rostbit.chr \
;              --mirroring vertical --symbols rostbit.sym
; With `matnes-check ... --debug-port` the game reports events (TITLE, DEMO,
; JUMP, LAND, FIRE, HIT, KILL, HURT, PICK, CHECKPOINT, DEATH, BOSS, WIN, ...)
; on stderr; see README.md.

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
tmp4 = $0A
tmp5 = $0B
tmp6 = $0C
tmp7 = $0D
act_i = $0E           ; Index of the actor (or shot) being processed.
oam_ptr = $0F         ; Next free byte in shadow OAM.

frame = $10
nmi_ready = $11
state = $12           ; 0 title, 1 playing, 2 end screen, 3 password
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

sfx_req_p = $70       ; Sound (sound.asm): effect requests from the game,
sfx_req_n = $71       ; the rest belongs to sound_update in the NMI.
sp_ptr = $72          ; 2 bytes
sp_left = $74
sp_hi = $75
sn_ptr = $76          ; 2 bytes
sn_left = $78
mus_on = $79
mus_tempo = $7A
mus_ptr0 = $7B        ; 2 bytes
mus_ptr1 = $7D        ; 2 bytes
mus_start0 = $7F      ; 2 bytes
mus_start1 = $81      ; 2 bytes
mus_wait0 = $83
mus_wait1 = $84
mus_vol = $85
snd_pal = $86         ; 1 on PAL (period table), from detect_region.
snd_t0 = $87

lvl_data = $88        ; The current level (load_level copies its level_table
lvl_cols = $8A        ; entry here, LEVEL_ENTRY bytes): map, width in columns,
lvl_max_cam = $8B     ; camera limit (2 bytes), spawn list (2 bytes) and count,
lvl_spawns = $8D      ; boss room flag, exit x (2 bytes, 0 = none) and the
lvl_spawn_count = $8F ; background palette (2 bytes).
lvl_boss = $90        ; Boss kind (boss.asm BOSS_*), 0 none.
lvl_exit = $91
lvl_palette = $93
level = $95           ; 0-based level number.
boots = $96           ; Magnet boots collected.
magnet = $97          ; Bitt hangs from a magnet plate.
spawn_off = $98       ; Byte offset of the spawn entry being handled.
next_pending = $99    ; End screen leads to the next level (1) or the title (0).
boss_room = $9A       ; 2 bytes: camera x the boss fight locks to.
draw_pass = $9C       ; draw_actors: pass, first slot, slots left.
draw_rot = $9D
draw_count = $9E
end_score = $9F       ; End screen shows the score (1) or not (0).
pw_letters = $A0      ; Password screen: four letters 0-25 ...
pw_cursor = $A4       ; ... and the one being changed.
ovf_frames = $A5      ; Play frames with more than 8 sprites on a line
                      ; (PPU sprite overflow flag), for tests.
time_attack = $A6     ; Time attack (timeattack.asm): on, its level, the
ta_level = $A7        ; title menu cursor, the running time (minutes,
menu_cursor = $A8     ; seconds, frames), the best times (3 bytes per
ta_min = $A9          ; level), a new best, and the slot shown.
ta_sec = $AA
ta_frm = $AB
ta_best = $AC         ; $AC..$B7 (four levels)
ta_new = $B8
ta_slot = $B9
lvl_mode = $BA        ; Level mode from level_table: 0 normal, 1 collapse.
collapse_sub = $BB    ; Collapse (collapse.asm): camera subpixel, start
collapse_wait = $BC   ; delay, frames to the next falling rock.
collapse_rock = $BD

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

energy = $40          ; 0..MAX_ENERGY steps.
lives = $41
invuln = $42          ; Frames of blinking invulnerability left.
charge = $43          ; Frames B has been held (0 = not charging).
score = $44           ; 6 decimal digits, most significant first ($44..$49).
bolts = $4A
check_x_lo = $4B      ; Restart point (last checkpoint).
check_x_hi = $4C
check_y = $4D
dead_timer = $4E      ; Frames until restart after a death (0 = alive).
hurt_lock = $4F       ; Frames of knockback without run control.
cam_col = $50
spr_x = $51           ; put_sprite / put_pair arguments.
spr_y = $52
spr_tile = $53
spr_attr = $54
box_ax_lo = $55       ; boxes_overlap arguments: box A and box B.
box_ax_hi = $56
box_ay = $57
box_aw = $58
box_ah = $59
box_bx_lo = $5A
box_bx_hi = $5B
box_by = $5C
box_bw = $5D
box_bh = $5E
oam_full = $5F
sx_lo = $60           ; Screen x of the object being drawn (signed 16-bit).
sx_hi = $61
lag_frames = $62      ; NMIs that found the frame unfinished during play.
paused = $64
tick = $63            ; Play frames since the last (re)start: drives enemies,
                      ; so NTSC and PAL agree (frame differs from power-on).

OAM = $0200           ; Shadow OAM, copied by DMA in NMI.
COLBUF = $0300        ; 2 x 30 tiles of the column being streamed.
ATTRBUF = $0340       ; 8 attribute bytes for that column.
ATTRSHADOW = $0400    ; 2 x 64 attribute bytes (both nametables).

; Object tables (structure of arrays). Shots: the player's 3 gun slots.
NUM_SHOTS = 3
SHOT_KIND = $0500     ; 0 free, 1 spark, 2 charged.
SHOT_XL = $0503
SHOT_XH = $0506
SHOT_Y = $0509
SHOT_DIR = $050C      ; 0 right, 1 left.
SHOT_MASK = $050F     ; Actors a charged shot has already hit (bit per slot).
; Actors: enemies, items, checkpoint lamps and explosions.
NUM_ACTORS = 6
ACT_TYPE = $0520
ACT_XL = $0526
ACT_XH = $052C
ACT_Y = $0532
ACT_YSUB = $0538
ACT_VY = $053E        ; Signed, 1/16 pixel per frame.
ACT_DIR = $0544       ; 0 right, 1 left.
ACT_HP = $054A
ACT_TIMER = $0550
ACT_STATE = $0556
ACT_SPAWN = $055C     ; Index in the spawn list, $FF for none.
ACT_FLASH = $0562     ; Frames of hit flash.
ACT_BASE_Y = $0568
; Enemy bullets.
NUM_BULLETS = 4
BUL_ON = $0580
BUL_XL = $0584
BUL_XH = $0588
BUL_Y = $058C
BUL_DX = $0590        ; Signed pixels per frame.
BUL_DY = $0594
SPAWNF = $0600        ; Flags per spawn-list entry (SPAWN_ACTIVE/WAIT/GONE).
BOSS_STATE = $0700    ; The Drill (boss.asm).
BOSS_XL = $0701
BOSS_XH = $0702
BOSS_DIR = $0703
BOSS_HEALTH = $0704
BOSS_TIMER = $0705
BOSS_FLASH = $0706
BOSS_Y = $0707        ; The Core (core.asm): its y and bob phase.
BOSS_PHASE = $0708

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
    JSR sound_init
    JSR time_attack_init
    LDA #0
    JSR load_level    ; Title palette and level 1.
@vblank2:
    BIT PPUSTATUS
    BPL @vblank2
    LDA #CTRL_BASE
    STA scroll_ctrl
    STA PPUCTRL
    JSR detect_region
    JSR enter_title

main_loop:
    JSR read_input
    LDA state
    BNE @play
    JSR title_update
    JMP @frame_done
@play:
    CMP #2
    BNE @password
    JSR victory_update
    JMP @frame_done
@password:
    CMP #3
    BNE @game
    JSR password_update
    JMP @frame_done
@game:
    JSR game_update
@frame_done:
    LDA #1
    STA nmi_ready
@wait:
    LDA nmi_ready
    BNE @wait
    JMP main_loop

; NMI: sprite DMA, at most one streamed column, scroll. Touches the PPU only
; when the main loop has finished a frame (nmi_ready = 1). Sound every frame.
nmi:
    PHA
    TXA
    PHA
    TYA
    PHA
    LDA state         ; Count play frames with a sprite overflow.
    CMP #1
    BNE @no_count
    LDA PPUSTATUS     ; Bit 5: overflow in the frame just drawn.
    AND #$20
    BEQ @no_count
    INC ovf_frames
@no_count:
    LDA nmi_ready
    BNE @ready
    LDA state
    BEQ @skip
    INC lag_frames
    JMP @skip
@ready:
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
    JSR sound_update
    PLA
    TAY
    PLA
    TAX
    PLA
irq:
    RTI

.include "src/video.asm"
.include "src/title.asm"
.include "src/password.asm"
.include "src/timeattack.asm"
.include "src/collapse.asm"
.include "src/input.asm"
.include "src/level.asm"
.include "src/player.asm"
.include "src/events.asm"
.include "src/game.asm"
.include "src/sprites.asm"
.include "src/gun.asm"
.include "src/actors.asm"
.include "src/boss.asm"
.include "src/core.asm"
.include "src/sound.asm"
.include "sound.inc"
.include "../lib/debug.asm"
.include "levels.inc"

.org $FFFA
.word nmi, reset, irq
