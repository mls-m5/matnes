; Rostbit: shadow-OAM allocation, the sprite HUD and hit boxes.
; Copyright (c) Mattias Lasersköld. All rights reserved.
;
; Every frame of play rebuilds shadow OAM from slot 0: HUD (11 sprites on two
; rows of their own), Bitt, shots, actors, bullets; unused slots are hidden.

PAL_BITT = 0          ; Sprite palettes (attribute bits 0-1).
PAL_GREY = 1          ; Charge blink, hit flash, unlit lamp.
PAL_WARM = 2          ; Shots, items, HUD, explosions, lit lamp.
PAL_ENEMY = 3
FLIP_H = $40
FLIP_V = $80

HUD_X = 16
HUD_ENERGY_Y = 19     ; OAM y (sprite top - 1), below the ceiling row.
HUD_SCORE_Y = 29
TILE_PIPS_2 = $40
TILE_PIPS_1 = $41
TILE_PIPS_0 = $42
TILE_DIGIT_0 = $50

draw_all:
    LDA #0
    STA oam_ptr
    STA oam_full
    LDA paused
    BEQ @hud
    JSR draw_pause
@hud:
    JSR draw_hud
    JSR draw_player
    JSR draw_boss
    JSR draw_shots
    JSR draw_actors   ; Also draws the bullets, before the explosions.
; Hides the shadow-OAM sprites after oam_ptr.
oam_finish:
    LDA oam_full
    BNE @done
    LDY oam_ptr
    LDA #$FF
@hide:
    STA OAM,Y
    INY
    INY
    INY
    INY
    BNE @hide
@done:
    RTS

; A = tile; spr_x, spr_y, spr_attr. Appends one sprite; keeps X.
put_sprite:
    LDY oam_full
    BNE @done
    LDY oam_ptr
    STA OAM+1,Y
    LDA spr_y
    STA OAM,Y
    LDA spr_attr
    STA OAM+2,Y
    LDA spr_x
    STA OAM+3,Y
    TYA
    CLC
    ADC #4
    STA oam_ptr
    BNE @done
    INC oam_full
@done:
    RTS

; A 16-pixel row: tiles spr_tile and spr_tile+1 at screen x sx (signed
; 16-bit) and spr_y, mirrored when spr_attr has FLIP_H. Halves outside the
; screen are skipped. Keeps X.
put_pair:
    LDA spr_tile
    STA tmp6
    STA tmp7
    LDA spr_attr
    AND #FLIP_H
    BEQ @normal
    INC tmp6
    JMP @left
@normal:
    INC tmp7
@left:
    LDA sx_hi
    BNE @right
    LDA sx_lo
    STA spr_x
    LDA tmp6
    JSR put_sprite
@right:
    CLC
    LDA sx_lo
    ADC #8
    STA spr_x
    LDA sx_hi
    ADC #0
    BNE @done
    LDA tmp7
    JMP put_sprite
@done:
    RTS

; 16x16 object: tiles spr_tile (top row) and spr_tile+2 (bottom row).
put_block16:
    JSR put_pair
    LDA spr_y
    CLC
    ADC #8
    STA spr_y
    INC spr_tile
    INC spr_tile
    JMP put_pair

; "PAUSE" in the middle of the screen.
TILE_PAUSE = $5A
draw_pause:
    LDA #PAL_WARM
    STA spr_attr
    LDA #111
    STA spr_y
    LDA #108
    STA spr_x
    LDX #0
@letter:
    TXA
    CLC
    ADC #TILE_PAUSE
    JSR put_sprite
    LDA spr_x
    CLC
    ADC #8
    STA spr_x
    INX
    CPX #5
    BNE @letter
    RTS

; Energy as four 2-step pips, lives as one digit, score as six digits.
draw_hud:
    LDA #PAL_WARM
    STA spr_attr
    LDA #HUD_ENERGY_Y
    STA spr_y
    LDA #HUD_X
    STA spr_x
    LDA energy
    STA tmp4
    LDX #4
@pips:
    LDA tmp4
    CMP #2
    BCS @full
    CMP #1
    BEQ @half
    LDA #TILE_PIPS_0
    BNE @put
@full:
    SBC #2            ; Carry set by CMP.
    STA tmp4
    LDA #TILE_PIPS_2
    BNE @put
@half:
    LDA #0
    STA tmp4
    LDA #TILE_PIPS_1
@put:
    JSR put_sprite
    LDA spr_x
    CLC
    ADC #8
    STA spr_x
    DEX
    BNE @pips
    CLC
    ADC #8            ; A = spr_x: leave one gap.
    STA spr_x
    LDA lives
    CLC
    ADC #TILE_DIGIT_0
    JSR put_sprite
    LDA #HUD_SCORE_Y
    STA spr_y
    LDA #HUD_X
    STA spr_x
    LDA time_attack
    BEQ @score
    JMP draw_time_hud
@score:
    LDX #0
@digits:
    LDA score,X
    CLC
    ADC #TILE_DIGIT_0
    JSR put_sprite
    LDA spr_x
    CLC
    ADC #8
    STA spr_x
    INX
    CPX #6
    BNE @digits
    RTS

; Carry set if box A and box B overlap (half-open boxes, A.x/B.x 16-bit).
boxes_overlap:
    SEC
    LDA box_ax_lo     ; d = A.x - B.x + A.w must be in 1 .. A.w + B.w - 1.
    SBC box_bx_lo
    STA tmp6
    LDA box_ax_hi
    SBC box_bx_hi
    STA tmp7
    CLC
    LDA tmp6
    ADC box_aw
    STA tmp6
    LDA tmp7
    ADC #0
    BNE @miss
    LDA box_aw
    CLC
    ADC box_bw
    STA tmp7
    LDA tmp6
    BEQ @miss
    CMP tmp7
    BCS @miss
    SEC               ; The same along y, with 9-bit difference.
    LDA box_ay
    SBC box_by
    STA tmp6
    LDA #0
    SBC #0
    STA tmp7
    CLC
    LDA tmp6
    ADC box_ah
    STA tmp6
    LDA tmp7
    ADC #0
    BNE @miss
    LDA box_ah
    CLC
    ADC box_bh
    STA tmp7
    LDA tmp6
    BEQ @miss
    CMP tmp7
    BCS @miss
    SEC
    RTS
@miss:
    CLC
    RTS

; Bitt's body as box A: x+2..x+13, y+2..y+23.
player_box_a:
    CLC
    LDA px_lo
    ADC #2
    STA box_ax_lo
    LDA px_hi
    ADC #0
    STA box_ax_hi
    LDA py_lo
    CLC
    ADC #2
    STA box_ay
    LDA #12
    STA box_aw
    LDA #22
    STA box_ah
    RTS

; Actor X as box B, from the per-type tables in actors.asm. Keeps X.
actor_box_b:
    LDY ACT_TYPE,X
    CLC
    LDA ACT_XL,X
    ADC type_box_x,Y
    STA box_bx_lo
    LDA ACT_XH,X
    ADC #0
    STA box_bx_hi
    CLC
    LDA ACT_Y,X
    ADC type_box_y,Y
    STA box_by
    LDA type_box_w,Y
    STA box_bw
    LDA type_box_h,Y
    STA box_bh
    RTS

; sx = 16-bit A:tmp4 (lo in tmp4, hi in A) minus the camera. Zero flag set
; (and A = 0) when the result's high byte is zero, i.e. x is on screen.
screen_x:
    STA tmp5
    SEC
    LDA tmp4
    SBC cam_lo
    STA sx_lo
    LDA tmp5
    SBC cam_hi
    STA sx_hi
    RTS
