; Rostbit: the Core, the boss of level 3. A machine sphere floating high up on
; the right of its chamber. It fires a spread of three bullets and opens its
; shield now and then; the open eye is level with a magnet plate in the
; ceiling, so Bitt must hang from the plate to hit it.
; Copyright (c) Mattias Lasersköld. All rights reserved.
;
; Shares the boss variables of boss.asm (BOSS_STATE, BOSS_XL/XH, BOSS_TIMER,
; BOSS_HEALTH, BOSS_FLASH) and adds BOSS_Y and BOSS_PHASE. States 0, 6 and 7
; mean the same as for The Drill (off, dying, won).

CORE_ROOM_X = CORE_COLUMN * 16
CORE_X = CORE_ROOM_X + 184      ; Fixed; 32 pixels wide, left of the wall.
CORE_BASE_Y = 84                ; Bobs 12 pixels above and below this.
CORE_HP = 16
CORE_DAMAGE = 3
CORE_INTRO_FRAMES = 90
CORE_CLOSED_FRAMES = 120
CORE_OPEN_FRAMES = 100
CORE_SHOT_AT = 20               ; The spread, this long after the shield closed.

CS_INTRO = 1
CS_CLOSED = 2
CS_OPEN = 3

core_update:
    LDA BOSS_FLASH
    BEQ @state
    DEC BOSS_FLASH
@state:
    LDA BOSS_STATE
    ASL A
    TAY
    LDA core_handlers+1,Y
    PHA
    LDA core_handlers,Y
    PHA
    RTS

core_handlers:
    .word core_off - 1, core_intro - 1, core_closed - 1, core_open - 1
    .word core_closed - 1, core_closed - 1, core_dying - 1, core_won - 1

; Starts when Bitt has dropped into the chamber (below the ledge, past its
; face).
core_off:
    LDA dead_timer
    BNE @done
    LDA py_lo
    CMP #120
    BCC @done
    LDA px_lo
    CMP #<(CORE_ROOM_X - 8)
    LDA px_hi
    SBC #>(CORE_ROOM_X - 8)
    BCC @done
    LDA #CS_INTRO
    STA BOSS_STATE
    LDA #CORE_INTRO_FRAMES
    STA BOSS_TIMER
    LDA #<CORE_X
    STA BOSS_XL
    LDA #>CORE_X
    STA BOSS_XH
    LDA #CORE_HP
    STA BOSS_HEALTH
    LDA #0
    STA BOSS_FLASH
    STA BOSS_PHASE
    LDA #<CORE_ROOM_X
    STA boss_room
    LDA #>CORE_ROOM_X
    STA boss_room+1
    JSR core_bob
    LDA #SONG_BOSS
    JSR music_play
    LDA #<event_boss_start_text
    LDX #>event_boss_start_text
    JMP dbg_print
@done:
    RTS

core_intro:
    JSR core_bob
    DEC BOSS_TIMER
    BNE core_touch
    JMP core_close

; Shield closed: invulnerable, fires one spread of three bullets.
core_closed:
    JSR core_bob
    DEC BOSS_TIMER
    BEQ @open
    LDA BOSS_TIMER
    CMP #CORE_CLOSED_FRAMES - CORE_SHOT_AT
    BNE core_touch
    JSR core_spread
    JMP core_touch
@open:
    LDA #CS_OPEN
    STA BOSS_STATE
    LDA #CORE_OPEN_FRAMES
    STA BOSS_TIMER
    LDA #<event_core_open_text
    LDX #>event_core_open_text
    JSR dbg_print
    JMP core_touch

; Shield open: the eye takes damage until the shield closes again.
core_open:
    JSR core_bob
    DEC BOSS_TIMER
    BNE core_touch
core_close:
    LDA #CS_CLOSED
    STA BOSS_STATE
    LDA #CORE_CLOSED_FRAMES
    STA BOSS_TIMER
; Contact with Bitt.
core_touch:
    LDA dead_timer
    BNE @done
    JSR player_box_a
    JSR core_box_b
    JSR boxes_overlap
    BCC @done
    LDA #CORE_DAMAGE
    JMP hurt_player
@done:
    RTS

; y = CORE_BASE_Y + 2 * wave (the Flyer's sway table), one step per 2 frames.
core_bob:
    INC BOSS_PHASE
    LDA BOSS_PHASE
    LSR A
    AND #31
    TAY
    LDA flyer_wave,Y
    ASL A
    CLC
    ADC #CORE_BASE_Y
    STA BOSS_Y
    RTS

; Three bullets from the eye (core_spread_dx/dy).
core_spread:
    LDX #0
@bullet:
    LDY #0
@find:
    LDA BUL_ON,Y
    BEQ @found
    INY
    CPY #NUM_BULLETS
    BNE @find
    RTS
@found:
    LDA #1
    STA BUL_ON,Y
    CLC
    LDA BOSS_XL
    ADC #8
    STA BUL_XL,Y
    LDA BOSS_XH
    ADC #0
    STA BUL_XH,Y
    LDA BOSS_Y
    CLC
    ADC #12
    STA BUL_Y,Y
    LDA core_spread_dx,X
    STA BUL_DX,Y
    LDA core_spread_dy,X
    STA BUL_DY,Y
    INX
    CPX #3
    BNE @bullet
    RTS

; Left, left and down, steeply down: the floor is in danger, the top of the
; block and the plate are not.
core_spread_dx:
    .byte 254, 255, 255
core_spread_dy:
    .byte 0, 1, 2

; Puffs over the sphere, then the win.
core_dying:
    DEC BOSS_TIMER
    BEQ @down
    LDA BOSS_TIMER
    AND #7
    BNE @done
    LDX #NUM_ACTORS - 1
@find:
    LDA ACT_TYPE,X
    BEQ @found
    DEX
    BPL @find
@done:
    RTS
@found:
    LDA BOSS_TIMER
    AND #$18
    CLC
    ADC BOSS_XL
    STA ACT_XL,X
    LDA BOSS_XH
    ADC #0
    STA ACT_XH,X
    LDA BOSS_TIMER
    AND #$30
    LSR A
    CLC
    ADC BOSS_Y
    STA ACT_Y,X
    JMP make_puff
@down:
    LDA #BS_WON
    STA BOSS_STATE
    LDA #BOSS_WON_FRAMES
    STA BOSS_TIMER
    RTS

core_won:
    DEC BOSS_TIMER
    BNE @done
    JSR event_win
    JMP enter_level_end
@done:
    RTS

; The sphere as box B: x+4..x+27, y+4..y+27.
core_box_b:
    CLC
    LDA BOSS_XL
    ADC #4
    STA box_bx_lo
    LDA BOSS_XH
    ADC #0
    STA box_bx_hi
    LDA BOSS_Y
    CLC
    ADC #4
    STA box_by
    LDA #24
    STA box_bw
    STA box_bh
    RTS

; Shot act_i (box A set) against the Core. Only the open eye takes damage;
; otherwise shots bounce off. Carry set if the shot was used up.
core_hit_shot:
    LDA BOSS_STATE
    CMP #CS_INTRO
    BCC @miss
    CMP #BS_DYING
    BCS @miss
    LDX act_i
    LDA SHOT_MASK,X
    AND #BOSS_SHOT_BIT
    BNE @miss
    JSR core_box_b
    JSR boxes_overlap
    BCC @miss
    LDX act_i
    LDA BOSS_STATE
    CMP #CS_OPEN
    BNE @bounce
    LDA #1
    LDY SHOT_KIND,X
    CPY #SHOT_SPARK
    BEQ @damage
    LDA SHOT_MASK,X
    ORA #BOSS_SHOT_BIT
    STA SHOT_MASK,X
    LDA #3
@damage:
    STA tmp4
    SEC
    LDA BOSS_HEALTH
    SBC tmp4
    BCS @alive
    LDA #0
@alive:
    STA BOSS_HEALTH
    LDA #6
    STA BOSS_FLASH
    JSR event_boss_hit
    LDA BOSS_HEALTH
    BNE @used
    LDA #BS_DYING
    STA BOSS_STATE
    LDA #BOSS_DYING_FRAMES
    STA BOSS_TIMER
    LDX #1            ; 10000 points.
    LDA #1
    JSR add_score
    JSR event_boss_down
@used:
    LDX act_i
    LDA SHOT_KIND,X
    CMP #SHOT_SPARK
    BNE @miss         ; A charged shot flies on.
    SEC
    RTS
@bounce:
    LDA #SFX_CLANK
    JSR play_sfx
    SEC
    RTS
@miss:
    CLC
    RTS

; 4x4 sprites: shutters closed ($80-$8F) or the open eye ($90-$9F), which
; glows warm every 8 frames; grey while hit.
draw_core:
    SEC
    LDA BOSS_XL
    SBC cam_lo
    STA tmp4
    LDA BOSS_XH
    SBC cam_hi
    STA tmp5
    LDA #$80
    LDY BOSS_STATE
    CPY #CS_OPEN
    BNE @tile
    LDA #$90
@tile:
    STA tmp6
    LDA #PAL_GREY
    LDY BOSS_FLASH
    BNE @attr
    LDA #PAL_ENEMY
    LDY BOSS_STATE
    CPY #CS_OPEN
    BNE @attr
    LDA tick
    AND #8
    BEQ @cold
    LDA #PAL_WARM
    BNE @attr
@cold:
    LDA #PAL_ENEMY
@attr:
    STA spr_attr
    LDA BOSS_Y
    SEC
    SBC #1
    STA spr_y
    LDX #0
@sprite:
    TXA               ; Screen x of this column = core x + 8c (16-bit).
    AND #3
    ASL A
    ASL A
    ASL A
    CLC
    ADC tmp4
    STA spr_x
    LDA tmp5
    ADC #0
    BNE @next
    TXA
    CLC
    ADC tmp6
    JSR put_sprite
@next:
    INX
    TXA
    AND #3
    BNE @sprite
    LDA spr_y
    CLC
    ADC #8
    STA spr_y
    CPX #16
    BNE @sprite
    RTS
