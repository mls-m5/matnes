; Rostbit: actors (enemies, items, checkpoint lamps, explosions), their spawn
; window and enemy bullets.
; Copyright (c) Mattias Lasersköld. All rights reserved.
;
; The level's spawn list (levels.inc, lvl_spawns) is scanned every
; frame. An entry spawns when its column is within one column of the screen,
; and an actor is culled 64 pixels outside it. A killed or culled entry waits
; until its column has left the window before it can spawn again; collected
; items never return.

ACT_CRAWLER = 1          ; Crawler: walks its platform, turns at walls and edges.
ACT_HOPPER = 2          ; Hopper: jumps towards Bitt at intervals.
ACT_FLYER = 3          ; Flyer: sways in a wave, dives when Bitt is below.
ACT_TURRET = 4          ; Turret: fires slow bullets in four directions.
ACT_ROCK = 5          ; Falling rock (the boss shakes them loose).
ACT_BOLT = 6
ACT_BATTERY = 7
ACT_LAMP = 8          ; Checkpoint.
ACT_PUFF = 9          ; Explosion.
ACT_PLAT = 10         ; Moving platform, 32x8, Bitt can ride it.
ACT_BOOTS = 11        ; The magnet boots (level 2).
FIRST_ITEM = ACT_BOLT ; Types below this are enemies (shootable, harmful).

HOPPER_WAIT = 70        ; Frames on the ground between jumps.
HOPPER_JUMP = 256 - 56  ; 3.5 px/frame up, in 1/16 px.
GRAVITY16 = 4         ; 1/4 px per frame squared.
MAX_FALL16 = 64
FLYER_DIVE = 2
TURRET_PERIOD = 110
PUFF_FRAMES = 24      ; Six explosion frames of four.

; Per type 0..11: hit points, contact damage, score (digit, amount).
type_hp:
    .byte 0, 2, 3, 2, 4, 1, 0, 0, 0, 0, 0, 0
type_damage:
    .byte 0, 1, 2, 2, 2, 2, 0, 0, 0, 0, 0, 0
type_score_digit:
    .byte 0, 3, 3, 3, 3, 4, 0, 0, 0, 0, 0, 0
type_score_amount:
    .byte 0, 1, 2, 3, 5, 1, 0, 0, 0, 0, 0, 0 ; Hundreds; the rock 10.
; Hit boxes relative to the actor's top-left corner.
type_box_x:
    .byte 0, 2, 2, 2, 2, 2, 4, 4, 4, 0, 0, 4
type_box_y:
    .byte 0, 4, 4, 1, 1, 2, 4, 4, 0, 0, 0, 4
type_box_w:
    .byte 0, 12, 12, 12, 12, 12, 8, 8, 8, 0, 32, 8
type_box_h:
    .byte 0, 9, 11, 9, 13, 12, 8, 8, 16, 0, 8, 8

spawn_update:
    JSR camera_column
    STA cam_col
    LDX #0
    STX spawn_off
@loop:
    CPX lvl_spawn_count
    BEQ @done
    LDA SPAWNF,X
    AND #SPAWN_GONE | SPAWN_ACTIVE
    BNE @next
    LDY spawn_off     ; t = column + 1 - cam_col; window is t = 0..18.
    LDA (lvl_spawns),Y
    CLC
    ADC #1
    SEC
    SBC cam_col
    STA tmp4
    LDA SPAWNF,X
    AND #SPAWN_WAIT
    BEQ @free
    LDA tmp4          ; Waiting: free again outside columns -2..18.
    CLC
    ADC #1
    CMP #21
    BCC @next
    LDA #0
    STA SPAWNF,X
    JMP @next
@free:
    LDA tmp4
    CMP #19
    BCS @next
    TXA
    PHA
    JSR spawn_actor
    PLA
    TAX
@next:
    CLC
    LDA spawn_off
    ADC #3
    STA spawn_off
    INX
    JMP @loop
@done:
    RTS

; X = spawn index, spawn_off its (column, row, kind) entry. Takes the first
; free actor slot, if any.
spawn_actor:
    LDY spawn_off     ; Column into tmp6, row into tmp5, kind into tmp4.
    LDA (lvl_spawns),Y
    STA tmp6
    INY
    LDA (lvl_spawns),Y
    STA tmp5
    INY
    LDA (lvl_spawns),Y
    STA tmp4
    LDY #0
@find:
    LDA ACT_TYPE,Y
    BEQ @found
    INY
    CPY #NUM_ACTORS
    BNE @find
    RTS
@found:
    LDA #SPAWN_ACTIVE
    STA SPAWNF,X
    TXA
    STA ACT_SPAWN,Y
    LDA tmp4
    STA ACT_TYPE,Y
    LDA #0            ; x = column * 16.
    STA tmp7
    ASL tmp6
    ROL tmp7
    ASL tmp6
    ROL tmp7
    ASL tmp6
    ROL tmp7
    ASL tmp6
    ROL tmp7
    LDA tmp6
    STA ACT_XL,Y
    LDA tmp7
    STA ACT_XH,Y
    LDA tmp5
    ASL A
    ASL A
    ASL A
    ASL A
    STA ACT_Y,Y
    STA ACT_BASE_Y,Y
    LDA #0
    STA ACT_YSUB,Y
    STA ACT_VY,Y
    STA ACT_TIMER,Y
    STA ACT_STATE,Y
    STA ACT_FLASH,Y
    LDA #1
    STA ACT_DIR,Y     ; Facing left, towards where Bitt comes from.
    LDX ACT_TYPE,Y
    LDA type_hp,X
    STA ACT_HP,Y
    RTS

actors_update:
    LDX #0
@loop:
    STX act_i
    LDA ACT_TYPE,X
    BEQ @next
    LDA ACT_FLASH,X
    BEQ @step
    DEC ACT_FLASH,X
@step:
    JSR @dispatch
    LDX act_i
    LDA ACT_TYPE,X
    BEQ @next
    JSR actor_cull
    LDX act_i
    LDA ACT_TYPE,X
    BEQ @next
    JSR actor_touch
@next:
    LDX act_i
    INX
    CPX #NUM_ACTORS
    BNE @loop
    RTS
@dispatch:
    LDA ACT_TYPE,X    ; RTS to the handler; its RTS returns after the JSR.
    ASL A
    TAY
    LDA actor_handlers+1,Y
    PHA
    LDA actor_handlers,Y
    PHA
    RTS

actor_handlers:
    .word actor_idle - 1, crawler_update - 1, hopper_update - 1, flyer_update - 1
    .word turret_update - 1, rock_update - 1, actor_idle - 1, actor_idle - 1
    .word lamp_update - 1, puff_update - 1, plat_update - 1, actor_idle - 1

actor_idle:
    RTS

; Removes actor X when it is more than 64 pixels outside the screen.
actor_cull:
    LDA ACT_TYPE,X    ; Platforms stay from 128 pixels left of the camera to
    CMP #ACT_PLAT     ; 384 right of it: in view through a whole sway even
    BNE @near         ; when Bitt waits at a pit edge.
    SEC
    LDA ACT_XL,X
    SBC cam_lo
    STA tmp4
    LDA ACT_XH,X
    SBC cam_hi
    STA tmp5
    CLC
    LDA tmp4
    ADC #128
    LDA tmp5
    ADC #0            ; High byte of x - cam + 128: 0 or 1 keeps it.
    CMP #2
    BCS actor_remove
    RTS
@near:
    SEC
    LDA ACT_XL,X
    SBC cam_lo
    STA tmp4
    LDA ACT_XH,X
    SBC cam_hi
    STA tmp5
    CLC
    LDA tmp4
    ADC #64
    STA tmp4
    LDA tmp5
    ADC #0
    BMI actor_remove
    BEQ @keep
    CMP #1
    BNE actor_remove
    LDA tmp4
    CMP #128
    BCS actor_remove
@keep:
    RTS

; Frees actor X; its spawn entry waits until it leaves the window.
actor_remove:
    LDA #0
    STA ACT_TYPE,X
    LDY ACT_SPAWN,X
    CPY #$FF
    BEQ @done
    LDA #SPAWN_WAIT
    STA SPAWNF,Y
@done:
    RTS

; Contact between Bitt and actor X: enemies hurt, items are picked up.
actor_touch:
    LDA dead_timer
    BNE @done
    LDA ACT_TYPE,X
    CMP #ACT_BOOTS
    BEQ @touchable
    CMP #ACT_LAMP
    BCS @done
@touchable:
    JSR player_box_a
    JSR actor_box_b
    JSR boxes_overlap
    BCC @done
    LDX act_i
    LDY ACT_TYPE,X
    CPY #ACT_BOLT
    BEQ @bolt
    CPY #ACT_BATTERY
    BEQ @battery
    CPY #ACT_BOOTS
    BEQ @boots
    LDA type_damage,Y
    JMP hurt_player
@bolt:
    JMP pick_bolt
@battery:
    JMP pick_battery
@boots:
    JMP pick_boots
@done:
    RTS

; A = damage to enemy act_i. Kills it at 0 hit points.
damage_actor:
    STA tmp4
    LDX act_i
    SEC
    LDA ACT_HP,X
    SBC tmp4
    BEQ @kill
    BCC @kill
    STA ACT_HP,X
    LDA #6
    STA ACT_FLASH,X
    JMP event_hit
@kill:
    LDA #0
    STA ACT_HP,X
    LDY ACT_TYPE,X
    LDA type_score_digit,Y
    PHA
    LDA type_score_amount,Y
    TAY
    PLA
    TAX
    TYA
    JSR add_score
    JSR event_kill
    LDX act_i
    JSR actor_remove
; Turns actor X into an explosion at its position.
make_puff:
    LDA #ACT_PUFF
    STA ACT_TYPE,X
    LDA #PUFF_FRAMES
    STA ACT_TIMER,X
    LDA #$FF
    STA ACT_SPAWN,X
    LDA #0
    STA ACT_FLASH,X
    RTS

puff_update:
    DEC ACT_TIMER,X
    BNE @done
    LDA #0
    STA ACT_TYPE,X
@done:
    RTS

; Moves actor X one pixel in its direction.
actor_walk:
    LDA ACT_DIR,X
    BNE @left
    INC ACT_XL,X
    BNE @done
    INC ACT_XH,X
@done:
    RTS
@left:
    LDA ACT_XL,X
    BNE @low
    DEC ACT_XH,X
@low:
    DEC ACT_XL,X
    RTS

; Carry set if the tile just ahead of actor X (in its direction) at
; y + A is solid. Clobbers X; reload it from act_i.
actor_ahead:
    CLC
    ADC ACT_Y,X
    STA tmp5
    LDA ACT_DIR,X
    BNE @left
    CLC
    LDA ACT_XL,X
    ADC #16
    STA probe_x_lo
    LDA ACT_XH,X
    ADC #0
    STA probe_x_hi
    LDA tmp5
    JMP solid_at
@left:
    SEC
    LDA ACT_XL,X
    SBC #1
    STA probe_x_lo
    LDA ACT_XH,X
    SBC #0
    STA probe_x_hi
    LDA tmp5
    JMP solid_at

; Carry set if actor X has solid ground at y = tmp4 under x+3 or x+12.
; Clobbers X.
actor_floor:
    CLC
    LDA ACT_XL,X
    ADC #3
    STA probe_x_lo
    LDA ACT_XH,X
    ADC #0
    STA probe_x_hi
    LDA tmp4
    JSR solid_at
    BCS @done
    LDX act_i
    CLC
    LDA ACT_XL,X
    ADC #12
    STA probe_x_lo
    LDA ACT_XH,X
    ADC #0
    STA probe_x_hi
    LDA tmp4
    JMP solid_at
@done:
    RTS

; Crawler: half a pixel per frame, turns at walls and at platform edges.
crawler_update:
    LDA tick
    AND #1
    BEQ @done
    LDA #8
    JSR actor_ahead
    BCS @turn
    LDX act_i
    LDA #16
    JSR actor_ahead
    BCC @turn
    LDX act_i
    JMP actor_walk
@turn:
    LDX act_i
    LDA ACT_DIR,X
    EOR #1
    STA ACT_DIR,X
@done:
    RTS

; Hopper: waits, then jumps towards Bitt with gravity until it lands.
hopper_update:
    LDA ACT_STATE,X
    BNE @air
    INC ACT_TIMER,X
    LDA ACT_TIMER,X
    CMP #HOPPER_WAIT
    BCC @done
    LDA #0
    STA ACT_TIMER,X
    LDA #1
    STA ACT_STATE,X
    LDA #HOPPER_JUMP
    STA ACT_VY,X
    LDA px_lo         ; Carry clear if Bitt is to the left.
    CMP ACT_XL,X
    LDA px_hi
    SBC ACT_XH,X
    LDA #0
    BCS @dir
    LDA #1
@dir:
    STA ACT_DIR,X
@done:
    RTS
@air:
    LDA #8
    JSR actor_ahead
    LDX act_i
    BCS @fall
    JSR actor_walk
@fall:
    JSR actor_fall
    LDA ACT_Y,X
    CMP #224
    BCS @gone
    LDA ACT_VY,X
    BMI @rising
    LDA ACT_Y,X
    CLC
    ADC #16
    STA tmp4
    JSR actor_floor
    LDX act_i
    BCC @in_air
    LDA tmp4
    AND #$F0
    SEC
    SBC #16
    STA ACT_Y,X
    LDA #0
    STA ACT_VY,X
    STA ACT_YSUB,X
    STA ACT_STATE,X
@in_air:
    RTS
@rising:
    LDA ACT_Y,X
    CLC
    ADC #1
    STA tmp4
    JSR actor_floor
    LDX act_i
    BCC @in_air
    LDA #0
    STA ACT_VY,X
    RTS
@gone:
    JMP actor_remove

; y += vy / 16 (signed), then gravity. Keeps X.
actor_fall:
    LDA ACT_VY,X
    ASL A
    ASL A
    ASL A
    ASL A
    CLC
    ADC ACT_YSUB,X
    STA ACT_YSUB,X
    PHP
    LDA ACT_VY,X
    CMP #$80
    ROR A
    CMP #$80
    ROR A
    CMP #$80
    ROR A
    CMP #$80
    ROR A
    PLP
    ADC ACT_Y,X
    STA ACT_Y,X
    LDA ACT_VY,X
    CLC
    ADC #GRAVITY16
    BMI @store
    CMP #MAX_FALL16
    BCC @store
    LDA #MAX_FALL16
@store:
    STA ACT_VY,X
    RTS

; Flyer: drifts and bobs around its spawn point; dives at Bitt below.
flyer_update:
    LDA ACT_STATE,X
    BEQ @patrol
    CMP #1
    BEQ @dive
    DEC ACT_Y,X       ; Climb back to the base line.
    LDA ACT_BASE_Y,X
    CMP ACT_Y,X
    BCC @done
    LDA #0
    STA ACT_STATE,X
@done:
    RTS
@dive:
    LDA py_lo         ; Dive to 8 pixels below Bitt's top: level with the gun.
    CLC
    ADC #8
    STA tmp4
    LDA ACT_Y,X
    CLC
    ADC #FLYER_DIVE
    STA ACT_Y,X
    CMP tmp4
    BCS @climb
    CMP #200
    BCS @climb
    ADC #18
    STA tmp4
    JSR actor_floor
    LDX act_i
    BCC @done
@climb:
    LDA #2
    STA ACT_STATE,X
    RTS
@patrol:
    INC ACT_TIMER,X
    LDA ACT_TIMER,X
    AND #63
    BNE @move
    LDA ACT_DIR,X
    EOR #1
    STA ACT_DIR,X
@move:
    LDA tick
    AND #1
    BEQ @bob
    JSR actor_walk
@bob:
    LDA ACT_TIMER,X
    LSR A
    AND #31
    TAY
    LDA flyer_wave,Y
    CLC
    ADC ACT_BASE_Y,X
    STA ACT_Y,X
    LDA py_lo         ; Dive if Bitt is below and within 12 pixels in x.
    CMP ACT_Y,X
    BCC @done
    SEC
    LDA px_lo
    SBC ACT_XL,X
    STA tmp4
    LDA px_hi
    SBC ACT_XH,X
    STA tmp5
    CLC
    LDA tmp4
    ADC #12
    STA tmp4
    LDA tmp5
    ADC #0
    BNE @done
    LDA tmp4
    CMP #24
    BCS @done
    LDA #1
    STA ACT_STATE,X
    RTS

flyer_wave:
    .byte 0, 1, 2, 3, 4, 5, 5, 6, 6, 6, 5, 5, 4, 3, 2, 1
    .byte 0, 255, 254, 253, 252, 251, 251, 250, 250, 250, 251, 251, 252, 253, 254, 255

; Turret: every TURRET_PERIOD frames, four bullets (right, left, down, up).
turret_update:
    INC ACT_TIMER,X
    LDA ACT_TIMER,X
    CMP #TURRET_PERIOD
    BCC @done
    LDA #0
    STA ACT_TIMER,X
    LDA #0
    STA tmp6
@shot:
    JSR fire_bullet
    LDX act_i
    INC tmp6
    LDA tmp6
    CMP #4
    BNE @shot
@done:
    RTS

turret_dx:
    .byte 1, 255, 0, 0
turret_dy:
    .byte 0, 0, 1, 255

; Bullet in direction tmp6 from the middle of actor X, if a slot is free.
fire_bullet:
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
    LDA ACT_XL,X
    ADC #4
    STA BUL_XL,Y
    LDA ACT_XH,X
    ADC #0
    STA BUL_XH,Y
    LDA ACT_Y,X
    CLC
    ADC #3
    STA BUL_Y,Y
    LDX tmp6
    LDA turret_dx,X
    STA BUL_DX,Y
    LDA turret_dy,X
    STA BUL_DY,Y
    RTS

; Falling rock: gravity until it hits the ground, then it crumbles.
rock_update:
    JSR actor_fall
    LDA ACT_Y,X
    CMP #224
    BCS @gone
    CLC
    ADC #16
    STA tmp4
    JSR actor_floor
    LDX act_i
    BCC @done
    LDA tmp4          ; Rest on the ground for the explosion.
    AND #$F0
    SEC
    SBC #16
    STA ACT_Y,X
    JMP make_puff
@gone:
    JMP actor_remove
@done:
    RTS

; Moving platform: sways PLAT_RANGE pixels right of its spawn point and back,
; one pixel per frame. The offset comes from tick (frames since the level or
; the last restart), not from when the platform spawned, so all platforms move
; in step, the gaps between them stay the same and they are always where the
; level design expects them. Carries Bitt when he stands on it. Home x is kept
; in ACT_TIMER (low) and ACT_HP (high), which platforms do not use otherwise.
PLAT_RANGE = 32
plat_update:
    LDA ACT_STATE,X
    BNE @moving
    LDA #1            ; First frame: remember home.
    STA ACT_STATE,X
    LDA ACT_XL,X
    STA ACT_TIMER,X
    LDA ACT_XH,X
    STA ACT_HP,X
@moving:
    JSR plat_carries  ; Before moving: is Bitt on it?
    ROR tmp7          ; Bit 7 = carried.
    LDX act_i
    LDA tick          ; Offset = triangle wave of tick, 0..31..0 over 64.
    AND #2 * PLAT_RANGE - 1
    CMP #PLAT_RANGE
    BCC @offset
    EOR #2 * PLAT_RANGE - 1
@offset:
    CLC
    ADC ACT_TIMER,X
    STA tmp4
    LDA ACT_HP,X
    ADC #0
    STA tmp5
    SEC               ; dx = new x - old x (a small signed step).
    LDA tmp4
    SBC ACT_XL,X
    STA tmp6
    LDA tmp4
    STA ACT_XL,X
    LDA tmp5
    STA ACT_XH,X
    BIT tmp7
    BPL @done
    LDA tmp6          ; Carry Bitt by dx.
    BMI @left
    CLC
    ADC px_lo
    STA px_lo
    LDA px_hi
    ADC #0
    STA px_hi
@done:
    RTS
@left:
    CLC
    ADC px_lo
    STA px_lo
    LDA px_hi
    ADC #$FF
    STA px_hi
    RTS

; Carry set if Bitt stands on platform X (feet on its top, inside its width).
plat_carries:
    LDA on_ground
    BEQ @no
    LDA dead_timer
    BNE @no
    LDA py_lo
    CLC
    ADC #24
    CMP ACT_Y,X
    BNE @no
    JMP plat_overlaps
@no:
    CLC
    RTS

; Carry set if Bitt's feet (x+3..x+12) are over platform X's 32 pixels.
plat_overlaps:
    CLC               ; d = px + 3 + 10 - plat x must be in 0..41.
    LDA px_lo
    ADC #13
    STA tmp4
    LDA px_hi
    ADC #0
    STA tmp5
    SEC
    LDA tmp4
    SBC ACT_XL,X
    STA tmp4
    LDA tmp5
    SBC ACT_XH,X
    BNE @no
    LDA tmp4
    CMP #42
    BCS @no
    SEC
    RTS
@no:
    CLC
    RTS

; For landing: carry set and A = top y if a platform is under Bitt's feet at
; y = tmp2 (falling or standing). Keeps tmp2.
probe_platforms:
    LDX #0
@loop:
    LDA ACT_TYPE,X
    CMP #ACT_PLAT
    BNE @next
    LDA tmp2
    SEC
    SBC ACT_Y,X
    CMP #6            ; Feet 0..5 pixels into its top.
    BCS @next
    JSR plat_overlaps
    BCC @next
    LDA ACT_Y,X
    SEC
    RTS
@next:
    INX
    CPX #NUM_ACTORS
    BNE @loop
    CLC
    RTS

; Checkpoint lamp: lights when Bitt reaches it and moves the restart point.
lamp_update:
    LDA ACT_STATE,X
    BNE @done
    SEC               ; Restart x = lamp x - 16: Bitt beside the lamp.
    LDA ACT_XL,X
    SBC #16
    STA tmp4
    LDA ACT_XH,X
    SBC #0
    STA tmp5
    LDA check_x_lo    ; Already at or past this lamp: just lit.
    CMP tmp4
    LDA check_x_hi
    SBC tmp5
    BCS @lit
    LDA px_lo
    CMP tmp4
    LDA px_hi
    SBC tmp5
    BCC @done
    LDA tmp4
    STA check_x_lo
    LDA tmp5
    STA check_x_hi
    LDA ACT_Y,X       ; The lamp stands on the floor: Bitt's y = lamp y - 8.
    SEC
    SBC #8
    STA check_y
    LDA #1
    STA ACT_STATE,X
    JMP event_checkpoint
@lit:
    LDA #1
    STA ACT_STATE,X
@done:
    RTS

bullets_update:
    LDX #0
@loop:
    STX act_i
    LDA BUL_ON,X
    BEQ @next
    JSR bullet_step
@next:
    LDX act_i
    INX
    CPX #NUM_BULLETS
    BNE @loop
    RTS

bullet_step:
    LDA BUL_DX,X
    AND #$80
    BEQ @positive
    LDA #$FF
@positive:
    STA tmp4
    CLC
    LDA BUL_XL,X
    ADC BUL_DX,X
    STA BUL_XL,X
    LDA BUL_XH,X
    ADC tmp4
    STA BUL_XH,X
    CLC
    LDA BUL_Y,X
    ADC BUL_DY,X
    STA BUL_Y,X
    CMP #232          ; Also catches leaving the top (wraps to $FF).
    BCS @remove
    LDA BUL_XL,X
    STA tmp4
    LDA BUL_XH,X
    JSR screen_x
    BNE @remove
    CLC
    LDA BUL_XL,X
    ADC #3
    STA probe_x_lo
    LDA BUL_XH,X
    ADC #0
    STA probe_x_hi
    LDA BUL_Y,X
    CLC
    ADC #3
    JSR solid_at
    LDX act_i
    BCS @remove
    LDA dead_timer
    BNE @done
    JSR player_box_a
    LDX act_i
    CLC
    LDA BUL_XL,X
    ADC #1
    STA box_bx_lo
    LDA BUL_XH,X
    ADC #0
    STA box_bx_hi
    LDA BUL_Y,X
    CLC
    ADC #1
    STA box_by
    LDA #5
    STA box_bw
    STA box_bh
    JSR boxes_overlap
    BCC @done
    LDA invuln
    BNE @done         ; Passes through a blinking Bitt.
    LDX act_i
    LDA #0
    STA BUL_ON,X
    LDA #1
    JMP hurt_player
@remove:
    LDA #0
    STA BUL_ON,X
@done:
    RTS

; Two passes: everything but explosions, then the explosions, so with the
; 8-sprites-per-line limit an explosion is lost before an enemy. The pass
; starts at a slot that rotates every frame, so overflow flickers instead of
; always hiding the same actor.
draw_actors:
    LDA frame         ; draw_rot = frame mod NUM_ACTORS.
@mod:
    CMP #NUM_ACTORS
    BCC @rot
    SBC #NUM_ACTORS
    JMP @mod
@rot:
    STA draw_rot
    LDA #0
    STA draw_pass
@pass:
    LDA #NUM_ACTORS
    STA draw_count
    LDX draw_rot
@loop:
    STX act_i
    LDA ACT_TYPE,X
    BEQ @next
    CMP #ACT_PUFF     ; Pass 0: no explosions; pass 1: only explosions.
    BEQ @puff
    LDA draw_pass
    BNE @next
    BEQ @draw
@puff:
    LDA draw_pass
    BEQ @next
@draw:
    LDA ACT_XL,X
    STA tmp4
    LDA ACT_XH,X
    JSR screen_x
    LDA sx_hi         ; Only -256..255: at least partly near the screen.
    BEQ @visible
    CMP #$FF
    BNE @next
@visible:
    LDA ACT_Y,X
    SEC
    SBC #1
    STA spr_y
    LDA #PAL_ENEMY
    LDY ACT_FLASH,X
    BEQ @palette
    LDA #PAL_GREY
@palette:
    LDY ACT_DIR,X     ; Art faces left; mirror when moving right.
    BNE @attr
    ORA #FLIP_H
@attr:
    STA spr_attr
    JSR @dispatch
@next:
    LDX act_i
    INX
    CPX #NUM_ACTORS
    BNE @counted
    LDX #0
@counted:
    DEC draw_count
    BNE @loop
    LDA draw_pass
    BNE @done
    JSR draw_bullets  ; Bullets before the explosions.
    INC draw_pass
    JMP @pass
@done:
    RTS
@dispatch:
    LDA ACT_TYPE,X
    ASL A
    TAY
    LDA draw_handlers+1,Y
    PHA
    LDA draw_handlers,Y
    PHA
    RTS

draw_handlers:
    .word actor_idle - 1, draw_crawler - 1, draw_hopper - 1, draw_flyer - 1
    .word draw_turret - 1, draw_rock - 1, draw_bolt - 1, draw_battery - 1
    .word draw_lamp - 1, draw_puff - 1, draw_plat - 1, draw_boots - 1

draw_crawler:
    LDA frame
    AND #8
    LSR A             ; 0 or 4.
    CLC
    ADC #$18
    STA spr_tile
    JMP put_block16

draw_hopper:
    LDA #$20
    LDY ACT_STATE,X
    BEQ @tile
    LDA #$24
@tile:
    STA spr_tile
    JMP put_block16

draw_flyer:
    LDA frame
    AND #4            ; 0 or 4.
    CLC
    ADC #$28
    STA spr_tile
    JMP put_block16

draw_turret:
    LDA spr_attr
    AND #3            ; Never mirrored.
    STA spr_attr
    LDA #$30
    STA spr_tile
    JMP put_block16

draw_rock:
    LDA #PAL_GREY
    STA spr_attr
    LDA #$44
    STA spr_tile
    JMP put_block16

; Platform: tiles $14, $15, $15, $16 in a row.
draw_plat:
    LDA #PAL_GREY
    STA spr_attr
    LDA #$14
    STA spr_tile
    JSR put_pair      ; $14 $15
    CLC
    LDA sx_lo
    ADC #16
    STA sx_lo
    LDA sx_hi
    ADC #0
    STA sx_hi
    INC spr_tile      ; $15 $16
    JMP put_pair

; Explosion: six frames of PUFF_FRAMES / 6 each (art/make_art.py boom): a
; small white core, a fast burst, then a ring that hollows out and fades with
; sparks. Centred on the 16x16 actor cell; 1x1, 2x2 or 3x3 sprites.
draw_puff:
    LDA #PUFF_FRAMES  ; Frame = (PUFF_FRAMES - timer) / 4.
    SEC
    SBC ACT_TIMER,X
    LSR A
    LSR A
    TAY
    LDA puff_palette,Y
    STA spr_attr
    LDA puff_tile,Y
    STA tmp6
    LDA puff_size,Y
    STA tmp7
    LDA puff_offset,Y ; Signed offset from the cell's top-left corner.
    PHA
    CLC
    ADC spr_y
    STA spr_y
    PLA
    STA tmp4
    LDA #0            ; Sign-extend the offset for x.
    BIT tmp4
    BPL @positive
    LDA #$FF
@positive:
    STA tmp5
    CLC
    LDA sx_lo
    ADC tmp4
    STA tmp4
    LDA sx_hi
    ADC tmp5
    STA tmp5
    JMP draw_grid

puff_size:
    .byte 1, 2, 3, 3, 3, 3, 3
puff_offset:
    .byte 4, 0, 252, 252, 252, 252, 252
puff_tile:
    .byte $A0, $A1, $A5, $AE, $B7, $C0, $C0
puff_palette:
    .byte PAL_GREY, PAL_GREY, PAL_WARM, PAL_WARM, PAL_WARM, PAL_WARM, PAL_WARM

; Square of tmp7 x tmp7 sprites, tiles tmp6, tmp6+1, ... row by row, top-left
; at screen x tmp4/tmp5 (signed 16-bit) and spr_y. Columns off screen are
; skipped. Uses Y and tmp0-tmp1; keeps X.
draw_grid:
    LDA #0
    STA tmp1          ; Row.
@row:
    LDA #0
    STA tmp0          ; Column.
@column:
    LDA tmp0
    ASL A
    ASL A
    ASL A
    CLC
    ADC tmp4
    STA spr_x
    LDA tmp5
    ADC #0
    BNE @skip
    LDA tmp6
    JSR put_sprite
@skip:
    INC tmp6
    INC tmp0
    LDA tmp0
    CMP tmp7
    BNE @column
    LDA spr_y
    CLC
    ADC #8
    STA spr_y
    INC tmp1
    LDA tmp1
    CMP tmp7
    BNE @row
    RTS

draw_boots:
    LDA #$39
    BNE draw_item
draw_bolt:
    LDA #$35
    BNE draw_item
draw_battery:
    LDA #$36
; One 8x8 sprite at (x+4, y+4) in the warm palette.
draw_item:
    STA spr_tile
    LDA #PAL_WARM
    STA spr_attr
    LDA spr_y
    CLC
    ADC #4
    STA spr_y
    CLC
    LDA sx_lo
    ADC #4
    STA spr_x
    LDA sx_hi
    ADC #0
    BNE @done
    LDA spr_tile
    JMP put_sprite
@done:
    RTS

; Lamp top and post at x+4; warm when lit, grey before.
draw_lamp:
    LDA #PAL_GREY
    LDY ACT_STATE,X
    BEQ @attr
    LDA #PAL_WARM
@attr:
    STA spr_attr
    CLC
    LDA sx_lo
    ADC #4
    STA spr_x
    LDA sx_hi
    ADC #0
    BNE @done
    LDA #$37
    JSR put_sprite
    LDA spr_y
    CLC
    ADC #8
    STA spr_y
    LDA #$38
    JMP put_sprite
@done:
    RTS

draw_bullets:
    LDA #PAL_ENEMY
    STA spr_attr
    LDX #0
@loop:
    LDA BUL_ON,X
    BEQ @next
    LDA BUL_XL,X
    STA tmp4
    LDA BUL_XH,X
    JSR screen_x
    BNE @next
    LDA sx_lo
    STA spr_x
    LDA BUL_Y,X
    SEC
    SBC #1
    STA spr_y
    LDA #$34
    JSR put_sprite
@next:
    INX
    CPX #NUM_BULLETS
    BNE @loop
    RTS
