; Rostbit: Bitt's movement, jump feel and collision against 16x16 metatiles.
; Copyright (c) Mattias Lasersköld. All rights reserved.
;
; Units: 1/256 pixel per frame. Physics runs once per frame (NTSC and PAL).
; Hitbox: x+2..x+13, y+2..y+23 inside the 16x24 sprite.

START_X = 32
START_Y = 168
ACCEL = $18
FRICTION = $20
MAX_SPEED = $0180
GRAVITY = $40
JUMP_SPEED = $0500     ; About 50 pixels with the button held.
CUT_SPEED = $0200      ; Releasing A while rising caps the upward speed.
MAX_FALL = $0400
COYOTE_FRAMES = 6      ; Jump still allowed this long after leaving a ledge.
BUFFER_FRAMES = 6      ; A pressed this long before landing still jumps.

reset_player:
    LDA #0
    STA px_sub
    STA px_hi
    STA py_sub
    STA py_hi
    STA vx_lo
    STA vx_hi
    STA vy_lo
    STA vy_hi
    STA coyote
    STA jump_buffer
    STA facing
    STA on_ground
    STA cam_lo
    STA cam_hi
    LDA #START_X
    STA px_lo
    LDA #START_Y
    STA py_lo
    STA peak_y
    RTS

player_update:
    JSR player_run
    JSR player_jump
    JSR player_move_x
    JMP player_move_y

player_run:
    LDA buttons
    AND #BTN_RIGHT
    BEQ @not_right
    LDA #0
    STA facing
    CLC
    LDA vx_lo
    ADC #ACCEL
    STA vx_lo
    LDA vx_hi
    ADC #0
    STA vx_hi
    BMI @done
    CMP #>MAX_SPEED
    BCC @done
    BNE @clamp_right
    LDA vx_lo
    CMP #<MAX_SPEED
    BCC @done
@clamp_right:
    LDA #<MAX_SPEED
    STA vx_lo
    LDA #>MAX_SPEED
    STA vx_hi
    RTS
@not_right:
    LDA buttons
    AND #BTN_LEFT
    BEQ @friction
    LDA #1
    STA facing
    SEC
    LDA vx_lo
    SBC #ACCEL
    STA vx_lo
    LDA vx_hi
    SBC #0
    STA vx_hi
    BPL @done
    CMP #>(65536 - MAX_SPEED)
    BCC @clamp_left
    BNE @done
    LDA vx_lo
    CMP #<(65536 - MAX_SPEED)
    BCS @done
@clamp_left:
    LDA #<(65536 - MAX_SPEED)
    STA vx_lo
    LDA #>(65536 - MAX_SPEED)
    STA vx_hi
@done:
    RTS
@friction:
    LDA vx_hi
    BMI @negative
    ORA vx_lo
    BEQ @done
    SEC
    LDA vx_lo
    SBC #FRICTION
    STA vx_lo
    LDA vx_hi
    SBC #0
    STA vx_hi
    BPL @done
    JMP @stop
@negative:
    CLC
    LDA vx_lo
    ADC #FRICTION
    STA vx_lo
    LDA vx_hi
    ADC #0
    STA vx_hi
    BMI @done
@stop:
    LDA #0
    STA vx_lo
    STA vx_hi
    RTS

player_jump:
    LDA pressed
    AND #BTN_A
    BEQ @no_press
    LDA #BUFFER_FRAMES
    STA jump_buffer
    JMP @try
@no_press:
    LDA jump_buffer
    BEQ @try
    DEC jump_buffer
@try:
    LDA jump_buffer
    BEQ @cut
    LDA on_ground
    BNE @jump
    LDA coyote
    BEQ @cut
@jump:
    LDA #'C'          ; Kind: C coyote, B buffered, G from the ground.
    LDX on_ground
    BEQ @kind
    LDA #'G'
    LDX jump_buffer
    CPX #BUFFER_FRAMES
    BEQ @kind
    LDA #'B'
@kind:
    STA tmp0
    LDA #<(65536 - JUMP_SPEED)
    STA vy_lo
    LDA #>(65536 - JUMP_SPEED)
    STA vy_hi
    LDA #0
    STA on_ground
    STA coyote
    STA jump_buffer
    LDA py_lo
    STA peak_y
    JSR event_jump
@cut:
    LDA buttons
    AND #BTN_A
    BNE @gravity
    LDA vy_hi
    BPL @gravity
    CMP #>(65536 - CUT_SPEED)
    BCS @gravity
    LDA #<(65536 - CUT_SPEED)
    STA vy_lo
    LDA #>(65536 - CUT_SPEED)
    STA vy_hi
@gravity:
    LDA on_ground
    BNE @done
    CLC
    LDA vy_lo
    ADC #GRAVITY
    STA vy_lo
    LDA vy_hi
    ADC #0
    STA vy_hi
    BMI @done
    CMP #>MAX_FALL
    BCC @done
    LDA #<MAX_FALL
    STA vy_lo
    LDA #>MAX_FALL
    STA vy_hi
@done:
    RTS

player_move_x:
    LDA vx_hi
    AND #$80
    BEQ @positive
    LDA #$FF
@positive:
    STA tmp0
    CLC
    LDA px_sub
    ADC vx_lo
    STA px_sub
    LDA px_lo
    ADC vx_hi
    STA px_lo
    LDA px_hi
    ADC tmp0
    STA px_hi
    LDA vx_hi
    BMI @left
    ORA vx_lo
    BEQ @done
    CLC
    LDA px_lo
    ADC #13
    STA probe_x_lo
    LDA px_hi
    ADC #0
    STA probe_x_hi
    JSR probe_side
    BCC @done
    LDA probe_x_lo     ; Stop with the right edge just left of the tile.
    AND #$F0
    SEC
    SBC #14
    STA px_lo
    LDA probe_x_hi
    SBC #0
    STA px_hi
    JMP @stop
@left:
    CLC
    LDA px_lo
    ADC #2
    STA probe_x_lo
    LDA px_hi
    ADC #0
    STA probe_x_hi
    JSR probe_side
    BCC @done
    LDA probe_x_lo     ; Stop with the left edge just right of the tile.
    AND #$F0
    CLC
    ADC #14
    STA px_lo
    LDA probe_x_hi
    ADC #0
    STA px_hi
@stop:
    LDA #0
    STA px_sub
    STA vx_lo
    STA vx_hi
@done:
    RTS

; Carry set if the column at probe_x is solid at y+2, y+12 or y+22.
probe_side:
    LDA py_hi
    BNE @clear
    LDA py_lo
    CLC
    ADC #2
    BCS @clear
    JSR solid_at
    BCS @hit
    LDA py_lo
    CLC
    ADC #12
    BCS @clear
    JSR solid_at
    BCS @hit
    LDA py_lo
    CLC
    ADC #22
    BCS @clear
    JSR solid_at
@hit:
    RTS
@clear:
    CLC
    RTS

; Carry set if x+3 or x+12 is solid at y = tmp2.
probe_feet:
    CLC
    LDA px_lo
    ADC #3
    STA probe_x_lo
    LDA px_hi
    ADC #0
    STA probe_x_hi
    LDA tmp2
    JSR solid_at
    BCS @hit
    CLC
    LDA px_lo
    ADC #12
    STA probe_x_lo
    LDA px_hi
    ADC #0
    STA probe_x_hi
    LDA tmp2
    JSR solid_at
@hit:
    RTS

player_move_y:
    LDA vy_hi
    AND #$80
    BEQ @positive
    LDA #$FF
@positive:
    STA tmp0
    CLC
    LDA py_sub
    ADC vy_lo
    STA py_sub
    LDA py_lo
    ADC vy_hi
    STA py_lo
    LDA py_hi
    ADC tmp0
    STA py_hi
    BNE @fell
    LDA py_lo
    CMP #232
    BCS @fell
    CMP peak_y
    BCS @no_peak
    STA peak_y
@no_peak:
    LDA vy_hi
    BMI @rising
    LDA py_lo          ; Falling or standing: feet at y+24.
    CLC
    ADC #24
    STA tmp2
    JSR probe_feet
    BCC @air
    LDA tmp2
    AND #$F0
    SEC
    SBC #24
    STA py_lo
    LDA #0
    STA py_sub
    STA vy_lo
    STA vy_hi
    LDA on_ground
    BNE @done
    LDA #1
    STA on_ground
    JMP event_land
@air:
    LDA on_ground
    BEQ @airborne
    LDA #0
    STA on_ground
    LDA #COYOTE_FRAMES
    STA coyote
    LDA py_lo
    STA peak_y
    JMP event_edge
@airborne:
    LDA coyote
    BEQ @done
    DEC coyote
@done:
    RTS
@rising:
    LDA py_lo          ; Head at y+2.
    CLC
    ADC #2
    STA tmp2
    JSR probe_feet
    BCC @done
    LDA tmp2
    AND #$F0
    CLC
    ADC #14
    STA py_lo
    LDA #0
    STA py_sub
    STA vy_lo
    STA vy_hi
    RTS
@fell:
    JSR event_pit
    JSR reset_player
    JMP redraw_level

; Bitt as 2x3 sprites. Frames: stand $00, run $06, jump $0C (pattern table 1).
draw_player:
    SEC
    LDA px_lo
    SBC cam_lo
    STA tmp0
    LDA py_lo
    SEC
    SBC #1
    STA tmp1
    LDA on_ground
    BNE @ground
    LDA #$0C
    BNE @base
@ground:
    LDA vx_lo
    ORA vx_hi
    BEQ @stand
    LDA frame
    AND #8
    BEQ @stand
    LDA #$06
    BNE @base
@stand:
    LDA #$00
@base:
    STA tmp2
    LDA facing
    BEQ @attr
    LDA #$40          ; Horizontal flip.
@attr:
    STA tmp3
    LDX #0
    LDY #0
@row:
    TYA
    ASL A
    ASL A
    ASL A
    CLC
    ADC tmp1
    STA OAM,X
    STA OAM+4,X
    TYA
    ASL A
    CLC
    ADC tmp2
    PHA
    LDA facing
    BNE @flipped
    PLA
    STA OAM+1,X
    CLC
    ADC #1
    STA OAM+5,X
    JMP @rest
@flipped:
    PLA
    STA OAM+5,X
    CLC
    ADC #1
    STA OAM+1,X
@rest:
    LDA tmp3
    STA OAM+2,X
    STA OAM+6,X
    LDA tmp0
    STA OAM+3,X
    CLC
    ADC #8
    STA OAM+7,X
    TXA
    CLC
    ADC #8
    TAX
    INY
    CPY #3
    BNE @row
    RTS
