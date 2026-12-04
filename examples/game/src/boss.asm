; Rostbit: The Drill, the boss of level 1. A drilling machine that charges from
; wall to wall in its room, drills itself stuck (rocks fall from the ceiling)
; and can only be damaged while it is stuck.
; Copyright (c) Mattias Lasersköld. All rights reserved.

BOSS_ROOM_X = BOSS_COLUMN * 16  ; Camera locks here; also the room's left wall.
BOSS_LEFT = BOSS_ROOM_X         ; Boss x range (its 32-pixel width inside).
BOSS_RIGHT = (LEVEL1_COLUMNS - 2) * 16 - 32
BOSS_FLOOR_Y = 192 - 32
BOSS_HP = 20
BOSS_DAMAGE = 3
BOSS_SPEED = 2
BOSS_STUCK_FRAMES = 120
BOSS_RECOVER_FRAMES = 16
BOSS_WAIT_FRAMES = 50
BOSS_INTRO_FRAMES = 90
BOSS_DYING_FRAMES = 120
BOSS_WON_FRAMES = 120
ROCK_EVERY = 24        ; Frames between rocks while the boss is stuck.
BOSS_SHOT_BIT = $40    ; SHOT_MASK bit: a charged shot hits the boss once.

BOSS_DRILL = 1         ; lvl_boss values.
BOSS_CORE = 2
BS_OFF = 0
BS_INTRO = 1
BS_WAIT = 2
BS_CHARGE = 3
BS_STUCK = 4
BS_RECOVER = 5
BS_DYING = 6
BS_WON = 7

; Called every play frame. Starts the fight when Bitt has dropped into the
; room, runs the state machine and Bitt's contact damage.
boss_update:
    LDA lvl_boss      ; Boss kind of this level: 0 none, 1 The Drill, 2 the Core.
    BNE @fight
    RTS
@fight:
    CMP #BOSS_CORE
    BNE @drill
    JMP core_update
@drill:
    LDA BOSS_FLASH
    BEQ @state
    DEC BOSS_FLASH
@state:
    LDA BOSS_STATE
    ASL A
    TAY
    LDA boss_handlers+1,Y
    PHA
    LDA boss_handlers,Y
    PHA
    RTS

boss_handlers:
    .word boss_off - 1, boss_intro - 1, boss_wait - 1, boss_charge - 1
    .word boss_stuck - 1, boss_recover - 1, boss_dying - 1, boss_won - 1

boss_off:
    LDA dead_timer
    BNE @done
    LDA py_lo         ; Below the ledge (y >= 120) ...
    CMP #120
    BCC @done
    LDA px_lo         ; ... and past its face: Bitt is in the room.
    CMP #<(BOSS_ROOM_X - 8)
    LDA px_hi
    SBC #>(BOSS_ROOM_X - 8)
    BCC @done
    LDA #BS_INTRO
    STA BOSS_STATE
    LDA #BOSS_INTRO_FRAMES
    STA BOSS_TIMER
    LDA #<BOSS_ROOM_X
    STA boss_room
    LDA #>BOSS_ROOM_X
    STA boss_room+1
    LDA #<BOSS_RIGHT
    STA BOSS_XL
    LDA #>BOSS_RIGHT
    STA BOSS_XH
    LDA #1
    STA BOSS_DIR
    LDA #BOSS_HP
    STA BOSS_HEALTH
    LDA #0
    STA BOSS_FLASH
    LDA #SONG_BOSS
    JSR music_play
    LDA #<event_boss_start_text
    LDX #>event_boss_start_text
    JMP dbg_print
@done:
    RTS

boss_intro:
boss_wait:
    DEC BOSS_TIMER
    BNE boss_touch
    LDA #BS_CHARGE
    STA BOSS_STATE
; Contact with Bitt.
boss_touch:
    LDA dead_timer
    BNE @done
    JSR player_box_a
    JSR boss_box_b
    JSR boxes_overlap
    BCC @done
    LDA #BOSS_DAMAGE
    JMP hurt_player
@done:
    RTS


; Towards the wall it faces; drills itself stuck there.
boss_charge:
    LDA BOSS_DIR
    BNE @left
    CLC
    LDA BOSS_XL
    ADC #BOSS_SPEED
    STA BOSS_XL
    LDA BOSS_XH
    ADC #0
    STA BOSS_XH
    LDA BOSS_XL
    CMP #<BOSS_RIGHT
    LDA BOSS_XH
    SBC #>BOSS_RIGHT
    BCC boss_touch
    LDA #<BOSS_RIGHT
    STA BOSS_XL
    LDA #>BOSS_RIGHT
    STA BOSS_XH
    JMP @stuck
@left:
    SEC
    LDA BOSS_XL
    SBC #BOSS_SPEED
    STA BOSS_XL
    LDA BOSS_XH
    SBC #0
    STA BOSS_XH
    LDA BOSS_XL
    CMP #<(BOSS_LEFT + 1)
    LDA BOSS_XH
    SBC #>(BOSS_LEFT + 1)
    BCS boss_touch
    LDA #<BOSS_LEFT
    STA BOSS_XL
    LDA #>BOSS_LEFT
    STA BOSS_XH
@stuck:
    LDA #BS_STUCK
    STA BOSS_STATE
    LDA #BOSS_STUCK_FRAMES
    STA BOSS_TIMER
    JSR event_boss_stuck
    JMP boss_touch

; Stuck in the wall: vulnerable, and the ceiling sheds three rocks.
boss_stuck:
    DEC BOSS_TIMER
    BEQ @free
    LDA BOSS_TIMER
    LDY #0
    CMP #BOSS_STUCK_FRAMES - 10
    BEQ @rock
    INY
    CMP #BOSS_STUCK_FRAMES - 10 - ROCK_EVERY
    BEQ @rock
    INY
    CMP #BOSS_STUCK_FRAMES - 10 - 2 * ROCK_EVERY
    BNE @touch
@rock:
    JSR drop_rock
@touch:
    JMP boss_touch
@free:
    LDA #BS_RECOVER
    STA BOSS_STATE
    LDA #BOSS_RECOVER_FRAMES
    STA BOSS_TIMER
    JMP boss_touch

; Backs out of the wall, then turns towards the other one.
boss_recover:
    LDA BOSS_DIR
    BEQ @back_left
    INC BOSS_XL
    BNE @timer
    INC BOSS_XH
    JMP @timer
@back_left:
    LDA BOSS_XL
    BNE @low
    DEC BOSS_XH
@low:
    DEC BOSS_XL
@timer:
    DEC BOSS_TIMER
    BNE @touch
    LDA BOSS_DIR
    EOR #1
    STA BOSS_DIR
    LDA #BS_WAIT
    STA BOSS_STATE
    LDA #BOSS_WAIT_FRAMES
    STA BOSS_TIMER
@touch:
    JMP boss_touch

; Explosions over the machine, then the win.
boss_dying:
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
    LDA BOSS_TIMER    ; Offsets 0..15 from the timer bits.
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
    ADC #BOSS_FLOOR_Y
    STA ACT_Y,X
    JMP make_puff
@down:
    LDA #BS_WON
    STA BOSS_STATE
    LDA #BOSS_WON_FRAMES
    STA BOSS_TIMER
    RTS

boss_won:
    DEC BOSS_TIMER
    BNE @done
    JSR event_win
    JMP enter_level_end
@done:
    RTS

; Rock Y (0..2) from the ceiling. The three spots step away from the wall the
; boss is stuck in, so there are safe places between them.
rock_offsets:
    .byte 40, 88, 136                       ; Boss stuck left.
    .byte 168, 120, 72                      ; Boss stuck right.
drop_rock:
    LDA BOSS_DIR      ; 1 = stuck in the left wall.
    BNE @spot
    INY
    INY
    INY
@spot:
    LDX #NUM_ACTORS - 1
@find:
    LDA ACT_TYPE,X
    BEQ @found
    DEX
    BPL @find
    RTS
@found:
    CLC
    LDA rock_offsets,Y
    ADC #<BOSS_ROOM_X
    STA ACT_XL,X
    LDA #>BOSS_ROOM_X
    ADC #0
    STA ACT_XH,X
    LDA #ACT_ROCK
    STA ACT_TYPE,X
    LDA #16
    STA ACT_Y,X
    LDA #0
    STA ACT_YSUB,X
    STA ACT_VY,X
    STA ACT_FLASH,X
    STA ACT_STATE,X
    LDA #1
    STA ACT_HP,X
    LDA #$FF
    STA ACT_SPAWN,X
    RTS

; Boss body as box B: x+2..x+29, y+6..y+31.
boss_box_b:
    CLC
    LDA BOSS_XL
    ADC #2
    STA box_bx_lo
    LDA BOSS_XH
    ADC #0
    STA box_bx_hi
    LDA #BOSS_FLOOR_Y + 6
    STA box_by
    LDA #28
    STA box_bw
    LDA #26
    STA box_bh
    RTS

; Shot act_i (box A already set) against the boss. Only a stuck boss takes
; damage; otherwise sparks bounce off. Carry set if the shot was used up.
shot_hit_boss:
    LDA lvl_boss
    CMP #BOSS_CORE
    BNE @drill
    JMP core_hit_shot
@drill:
    LDA BOSS_STATE
    CMP #BS_INTRO
    BCC @miss
    CMP #BS_DYING
    BCS @miss
    LDX act_i
    LDA SHOT_MASK,X
    AND #BOSS_SHOT_BIT
    BNE @miss
    JSR boss_box_b
    JSR boxes_overlap
    BCC @miss
    LDX act_i
    LDA BOSS_STATE
    CMP #BS_STUCK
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
    LDX #2            ; 5000 points.
    LDA #5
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

; Camera target while the fight runs: the room (boss_room), reached at 3
; pixels a frame.
boss_camera:
    LDA lvl_boss
    BEQ @free
    LDA BOSS_STATE
    BEQ @free
    CMP #BS_WON
    BEQ @free
    LDA cam_lo
    CLC
    ADC #3
    STA tmp0
    LDA cam_hi
    ADC #0
    STA tmp1
    LDA tmp0
    CMP boss_room
    LDA tmp1
    SBC boss_room+1
    BCC @locked
    LDA boss_room
    STA tmp0
    LDA boss_room+1
    STA tmp1
@locked:
    SEC
    RTS
@free:
    CLC
    RTS

draw_boss:
    LDA BOSS_STATE
    BEQ @hidden
    CMP #BS_WON
    BNE @shown
@hidden:
    RTS
@shown:
    LDA lvl_boss
    CMP #BOSS_CORE
    BNE @drill
    JMP draw_core
@drill:
    SEC
    LDA BOSS_XL
    SBC cam_lo
    STA tmp4
    LDA BOSS_XH
    SBC cam_hi
    STA tmp5
    LDA BOSS_STATE    ; Shake while stuck.
    CMP #BS_STUCK
    BNE @frame
    LDA tick
    AND #2
    LSR A
    CLC
    ADC tmp4
    STA tmp4
    LDA tmp5
    ADC #0
    STA tmp5
@frame:
    LDA #$60
    LDY BOSS_STATE
    CPY #BS_CHARGE
    BEQ @turning
    CPY #BS_STUCK
    BNE @still
@turning:
    LDA tick          ; The drill turns.
    AND #4
    ASL A
    ASL A
    ADC #$60          ; $60 or $70.
@still:
    STA tmp6          ; First tile.
    LDA #PAL_GREY     ; Hit flash.
    LDY BOSS_FLASH
    BNE @attr
    LDA #PAL_ENEMY
    LDY BOSS_STATE    ; Stuck and vulnerable: glows hot every 8 frames.
    CPY #BS_STUCK
    BNE @attr
    LDA tick
    AND #8
    BEQ @cold
    LDA #PAL_WARM
    BNE @attr
@cold:
    LDA #PAL_ENEMY
@attr:
    LDY BOSS_DIR      ; Art faces left; mirror when it faces right.
    BNE @store
    ORA #FLIP_H
@store:
    STA spr_attr
    LDA #BOSS_FLOOR_Y - 1
    STA spr_y
    LDX #0            ; Tile index 0..15.
@tile:
    TXA               ; Column c = X & 3, mirrored when flipped.
    AND #3
    STA tmp7
    LDA spr_attr
    AND #FLIP_H
    BEQ @column
    LDA #3
    SEC
    SBC tmp7
    STA tmp7
@column:
    TXA               ; Screen x of this column = boss x + 8c (16-bit).
    AND #3
    ASL A
    ASL A
    ASL A
    CLC
    ADC tmp4
    STA spr_x
    LDA tmp5
    ADC #0
    BNE @next         ; Off screen.
    TXA               ; Tile = first + row * 4 + mirrored column.
    AND #$0C
    ORA tmp7
    CLC
    ADC tmp6
    JSR put_sprite
@next:
    INX
    TXA
    AND #3
    BNE @tile
    LDA spr_y
    CLC
    ADC #8
    STA spr_y
    CPX #16
    BNE @tile
@done:
    RTS
