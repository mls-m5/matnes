; Rostbit: game state, attract demo script and debug-port event lines.
; Copyright (c) Mattias Lasersköld. All rights reserved.

start_game:
    LDA #1
    STA state
    JSR reset_player
    JSR redraw_level
    LDA #<event_play
    LDX #>event_play
    LDY demo_mode
    BEQ @print
    LDA #<event_demo
    LDX #>event_demo
@print:
    JMP dbg_print

game_update:
    LDA demo_done
    BEQ @run
    JSR event_end
    JMP enter_title
@run:
    JSR player_update
    JSR update_camera
    JMP draw_player

; "JUMP k X=xxxx Y=yy" with k = tmp0 (G ground, C coyote, B buffered).
event_jump:
    LDA #<event_jump_text
    LDX #>event_jump_text
    JSR dbg_print
    LDA tmp0
    STA DEBUG_PORT
    JSR print_position
    JMP dbg_newline

; "LAND X=xxxx Y=yy PEAK=yy"
event_land:
    LDA #<event_land_text
    LDX #>event_land_text
    JSR dbg_print
    JSR print_position
    LDA #<event_peak_text
    LDX #>event_peak_text
    JSR dbg_print
    LDA peak_y
    JSR dbg_hex
    LDA py_lo
    STA peak_y
    JMP dbg_newline

; "EDGE X=xxxx Y=yy": walked off a ledge; coyote time starts.
event_edge:
    LDA #<event_edge_text
    LDX #>event_edge_text
    JSR dbg_print
    JSR print_position
    JMP dbg_newline

event_pit:
    LDA #<event_pit_text
    LDX #>event_pit_text
    JSR dbg_print
    JSR print_position
    JMP dbg_newline

; "END X=xxxx Y=yy CAM=xxxx"
event_end:
    LDA #<event_end_text
    LDX #>event_end_text
    JSR dbg_print
    JSR print_position
    LDA #<event_cam_text
    LDX #>event_cam_text
    JSR dbg_print
    LDA cam_hi
    JSR dbg_hex
    LDA cam_lo
    JSR dbg_hex
    JMP dbg_newline

print_position:
    LDA #<event_x_text
    LDX #>event_x_text
    JSR dbg_print
    LDA px_hi
    JSR dbg_hex
    LDA px_lo
    JSR dbg_hex
    LDA #<event_y_text
    LDX #>event_y_text
    JSR dbg_print
    LDA py_lo
    JMP dbg_hex

event_title:
    .byte "TITLE\n", 0
event_play:
    .byte "PLAY\n", 0
event_demo:
    .byte "DEMO\n", 0
event_jump_text:
    .byte "JUMP ", 0
event_land_text:
    .byte "LAND", 0
event_edge_text:
    .byte "EDGE", 0
event_pit_text:
    .byte "PIT", 0
event_end_text:
    .byte "END", 0
event_x_text:
    .byte " X=", 0
event_y_text:
    .byte " Y=", 0
event_peak_text:
    .byte " PEAK=", 0
event_cam_text:
    .byte " CAM=", 0

; Recorded attract-demo input: (buttons, frames) pairs, 0 frames ends.
demo_script:
    .byte 0, 20
    .byte BTN_RIGHT, 180
    .byte BTN_RIGHT | BTN_A, 30   ; Full jump over the first pit.
    .byte BTN_RIGHT, 135
    .byte BTN_RIGHT | BTN_A, 30   ; Up the 32-pixel step.
    .byte BTN_RIGHT, 209
    .byte BTN_RIGHT | BTN_A, 30   ; Off the ledge, then jump in coyote time.
    .byte BTN_RIGHT, 14
    .byte BTN_RIGHT | BTN_A, 30   ; Pressed before landing: buffered jump.
    .byte BTN_RIGHT, 20
    .byte BTN_RIGHT | BTN_A, 4    ; Short tap: low jump.
    .byte BTN_RIGHT, 30
    .byte BTN_LEFT, 40            ; Turn around and scroll back a little.
    .byte 0, 30
    .byte 0, 0
