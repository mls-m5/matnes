; Rostbit: the collapse (level 4). The camera scrolls on by itself; the left
; edge of the screen pushes Bitt along and crushes him against a wall, and
; rocks keep falling ahead of him.
; Copyright (c) Mattias Lasersköld. All rights reserved.

COLLAPSE_SPEED = 192        ; Camera speed in 1/256 px per frame (0.75 px).
COLLAPSE_DELAY = 120        ; Frames before the scrolling starts (or resumes).
COLLAPSE_ROCK_EVERY = 100   ; Frames between falling rocks.
COLLAPSE_ROCK_AHEAD = 224   ; Rocks fall this far right of the screen's edge.
COLLAPSE_RIGHT = 240        ; Bitt may not run further right than this.

; camera_follow in collapse mode: carry set and tmp0/tmp1 = the new camera.
collapse_camera:
    LDA lvl_mode
    BNE @scroll
    CLC
    RTS
@scroll:
    LDA cam_lo
    STA tmp0
    LDA cam_hi
    STA tmp1
    LDA dead_timer    ; The collapse waits while Bitt is dying ...
    BNE @hold
    LDA collapse_wait ; ... and at a (re)start.
    BEQ @move
    DEC collapse_wait
@hold:
    SEC
    RTS
@move:
    CLC
    LDA collapse_sub
    ADC #COLLAPSE_SPEED
    STA collapse_sub
    LDA tmp0
    ADC #0
    STA tmp0
    LDA tmp1
    ADC #0
    STA tmp1
    LDA tmp1          ; Not past the end of the level.
    CMP lvl_max_cam+1
    BCC @done
    BNE @clamp
    LDA tmp0
    CMP lvl_max_cam
    BCC @done
@clamp:
    LDA lvl_max_cam
    STA tmp0
    LDA lvl_max_cam+1
    STA tmp1
@done:
    SEC
    RTS

; From respawn: the camera just left of Bitt, the delay, the first rock.
collapse_reset:
    LDA lvl_mode
    BEQ @done
    SEC
    LDA px_lo
    SBC #32
    STA cam_lo
    LDA px_hi
    SBC #0
    STA cam_hi
    BCS @positive
    LDA #0
    STA cam_lo
    STA cam_hi
@positive:
    LDA #0
    STA collapse_sub
    LDA #COLLAPSE_DELAY
    STA collapse_wait
    LDA #COLLAPSE_ROCK_EVERY
    STA collapse_rock
    JMP set_scroll_ctrl
@done:
    RTS

; Every play frame after the camera moved: the screen's edges and the rocks.
collapse_update:
    LDA lvl_mode
    BEQ @done
    LDA dead_timer
    BNE @done
    LDA px_lo         ; Left edge: push Bitt along.
    CMP cam_lo
    LDA px_hi
    SBC cam_hi
    BCS @right
    LDA cam_lo        ; (His speed stays, so he can run away from the edge.)
    STA px_lo
    LDA cam_hi
    STA px_hi
    CLC               ; A wall right of him: crushed.
    LDA px_lo
    ADC #13
    STA probe_x_lo
    LDA px_hi
    ADC #0
    STA probe_x_hi
    LDA py_hi
    BNE @rocks
    LDA py_lo
    CLC
    ADC #12
    JSR solid_at
    BCC @rocks
    JSR event_crush
    JMP player_die
@right:
    CLC               ; Right edge: no running off the screen.
    LDA cam_lo
    ADC #COLLAPSE_RIGHT
    STA tmp4
    LDA cam_hi
    ADC #0
    STA tmp5
    LDA tmp4
    CMP px_lo
    LDA tmp5
    SBC px_hi
    BCS @rocks
    LDA tmp4
    STA px_lo
    LDA tmp5
    STA px_hi
    LDA #0
    STA vx_lo
    STA vx_hi
@rocks:
    LDA collapse_wait
    BNE @done
    DEC collapse_rock
    BNE @done
    LDA #COLLAPSE_ROCK_EVERY
    STA collapse_rock
    LDX #NUM_ACTORS - 1
@find:
    LDA ACT_TYPE,X
    BEQ @found
    DEX
    BPL @find
@done:
    RTS
@found:
    CLC
    LDA cam_lo
    ADC #COLLAPSE_ROCK_AHEAD
    STA ACT_XL,X
    LDA cam_hi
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
