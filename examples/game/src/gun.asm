; Rostbit: the spark gun. B fires a spark (at most three in flight); holding
; B for CHARGE_FULL frames and releasing fires a charged shot that passes
; through enemies.
; Copyright (c) Mattias Lasersköld. All rights reserved.

SHOT_SPARK = 1
SHOT_CHARGED = 2
SHOT_SPEED = 4
CHARGE_FULL = 60      ; About one second at 60 Hz.
TILE_SPARK = $12      ; TILE_SPARK - 1 + kind.

gun_update:
    LDA pressed
    AND #BTN_B
    BEQ @not_pressed
    LDA #1
    STA charge
    LDA #SHOT_SPARK
    JMP fire_shot
@not_pressed:
    LDA buttons
    AND #BTN_B
    BEQ @released
    LDA charge
    BEQ @done
    CMP #CHARGE_FULL
    BCS @done
    INC charge
    RTS
@released:
    LDA charge
    CMP #CHARGE_FULL
    LDA #0
    STA charge        ; LDA/STA keep the carry from CMP.
    BCC @done
    LDA #SHOT_CHARGED
    JMP fire_shot
@done:
    RTS

; A = kind. Uses the first free slot; does nothing when all three are busy.
fire_shot:
    STA tmp4
    LDX #0
@find:
    LDA SHOT_KIND,X
    BEQ @found
    INX
    CPX #NUM_SHOTS
    BNE @find
    RTS
@found:
    LDA tmp4
    STA SHOT_KIND,X
    LDA #0
    STA SHOT_MASK,X
    LDA facing
    STA SHOT_DIR,X
    LDA py_lo         ; From the arm, about 13 pixels below the head.
    CLC
    ADC #10
    STA SHOT_Y,X
    CLC               ; From Bitt's middle: the first step reaches the arm,
    LDA px_lo         ; so an enemy touching Bitt is still hit.
    ADC #4
    STA SHOT_XL,X
    LDA px_hi
    ADC #0
    STA SHOT_XH,X
    JMP event_fire

shots_update:
    LDX #0
@loop:
    STX act_i
    LDA SHOT_KIND,X
    BEQ @next
    JSR shot_step
@next:
    LDX act_i
    INX
    CPX #NUM_SHOTS
    BNE @loop
    RTS

; Moves shot act_i; it ends off screen, in a wall or (spark) in an enemy.
shot_step:
    LDA SHOT_DIR,X
    BNE @left
    CLC
    LDA SHOT_XL,X
    ADC #SHOT_SPEED
    STA SHOT_XL,X
    LDA SHOT_XH,X
    ADC #0
    STA SHOT_XH,X
    JMP @moved
@left:
    SEC
    LDA SHOT_XL,X
    SBC #SHOT_SPEED
    STA SHOT_XL,X
    LDA SHOT_XH,X
    SBC #0
    STA SHOT_XH,X
@moved:
    LDA SHOT_XL,X
    STA tmp4
    LDA SHOT_XH,X
    JSR screen_x
    BNE @remove
    CLC
    LDA SHOT_XL,X
    ADC #3
    STA probe_x_lo
    LDA SHOT_XH,X
    ADC #0
    STA probe_x_hi
    LDA SHOT_Y,X
    CLC
    ADC #3
    JSR solid_at
    LDX act_i
    BCS @remove
    JSR shot_hit_actors
    LDX act_i
    LDA SHOT_KIND,X
    BEQ @done
    JSR shot_hit_boss ; Box A is still the shot.
    LDX act_i
    BCS @remove
@done:
    RTS
@remove:
    LDA #0
    STA SHOT_KIND,X
    RTS

; Shot act_i against every enemy. A spark deals 1 and ends; a charged shot
; deals 3 to each enemy once and flies on.
shot_hit_actors:
    CLC
    LDA SHOT_XL,X
    ADC #1
    STA box_ax_lo
    LDA SHOT_XH,X
    ADC #0
    STA box_ax_hi
    LDA SHOT_Y,X
    CLC
    ADC #1
    STA box_ay
    LDA #6
    STA box_aw
    STA box_ah
    TXA
    PHA               ; Shot index; act_i becomes the actor index.
    LDX #0
@actor:
    STX act_i
    LDA ACT_TYPE,X
    BEQ @next
    CMP #FIRST_ITEM
    BCS @next
    PLA
    PHA
    TAY
    LDA SHOT_MASK,Y
    AND bit_mask,X
    BNE @next
    JSR actor_box_b
    JSR boxes_overlap
    BCC @next
    PLA
    PHA
    TAY
    LDX act_i
    LDA SHOT_KIND,Y
    CMP #SHOT_SPARK
    BEQ @spark
    LDA SHOT_MASK,Y
    ORA bit_mask,X
    STA SHOT_MASK,Y
    LDA #3
    JSR damage_actor
    JMP @next
@spark:
    LDA #0
    STA SHOT_KIND,Y
    LDA #1
    JSR damage_actor
    JMP @done
@next:
    LDX act_i
    INX
    CPX #NUM_ACTORS
    BNE @actor
@done:
    PLA
    STA act_i
    RTS

bit_mask:
    .byte $01, $02, $04, $08, $10, $20, $40, $80

draw_shots:
    LDA #PAL_WARM
    STA spr_attr
    LDX #0
@loop:
    LDA SHOT_KIND,X
    BEQ @next
    LDA SHOT_XL,X
    STA tmp4
    LDA SHOT_XH,X
    JSR screen_x
    BNE @next
    LDA sx_lo
    STA spr_x
    LDA SHOT_Y,X
    SEC
    SBC #1
    STA spr_y
    LDA SHOT_KIND,X
    CLC
    ADC #TILE_SPARK - 1
    JSR put_sprite
@next:
    INX
    CPX #NUM_SHOTS
    BNE @loop
    RTS
