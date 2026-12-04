; Rostbit: time attack. One level from its start, timed in minutes, seconds
; and frames; deaths cost time, not lives. The result screen shows the time
; and the best time of the session for that level (RAM only, no battery).
; Copyright (c) Mattias Lasersköld. All rights reserved.

TA_NONE = $FF         ; ta_best minutes of a level without a time yet.

; Reset: no best times yet.
time_attack_init:
    LDA #TA_NONE
    STA ta_best
    STA ta_best+3
    STA ta_best+6
    STA ta_best+9
    RTS

start_time_attack:
    LDA #1
    STA state
    JSR new_game
    LDA #1
    STA time_attack
    LDA ta_level      ; Levels 2 and 3 need the magnet boots.
    BEQ @timer
    LDA #1
    STA boots
@timer:
    LDA #0
    STA ta_min
    STA ta_sec
    STA ta_frm
    LDA ta_level
    JSR begin_level
    LDA #<event_time_attack_text
    LDX #>event_time_attack_text
    JSR dbg_print
    LDA ta_level
    CLC
    ADC #'1'
    STA DEBUG_PORT
    JMP dbg_newline

; One frame of play (not while paused): frames, seconds, minutes (max 9:59).
time_attack_tick:
    LDA time_attack
    BEQ @done
    INC ta_frm
    LDA #60           ; Frames per second of this machine.
    LDY snd_pal
    BEQ @fps
    LDA #50
@fps:
    CMP ta_frm
    BNE @done
    LDA #0
    STA ta_frm
    INC ta_sec
    LDA ta_sec
    CMP #60
    BNE @done
    LDA #0
    STA ta_sec
    LDA ta_min
    CMP #9
    BCS @full
    INC ta_min
@done:
    RTS
@full:
    LDA #59           ; Stop at 9:59:xx.
    STA ta_sec
    RTS

; A = 0..99: X = tens, A = ones.
split_decimal:
    LDX #0
@tens:
    CMP #10
    BCC @done
    SBC #10
    INX
    JMP @tens
@done:
    RTS

; HUD row: the running time "M SS FF" in digit sprites.
draw_time_hud:
    LDA ta_min
    CLC
    ADC #TILE_DIGIT_0
    JSR put_sprite
    LDA spr_x
    CLC
    ADC #16
    STA spr_x
    LDA ta_sec
    JSR @pair
    LDA spr_x
    CLC
    ADC #8
    STA spr_x
    LDA ta_frm
@pair:
    JSR split_decimal
    PHA
    TXA
    CLC
    ADC #TILE_DIGIT_0
    JSR put_sprite
    LDA spr_x
    CLC
    ADC #8
    STA spr_x
    PLA
    CLC
    ADC #TILE_DIGIT_0
    JSR put_sprite
    LDA spr_x
    CLC
    ADC #8
    STA spr_x
    RTS

; At the level's end: keep the best time, report, show the result screen.
enter_time_result:
    LDA ta_level      ; Y = offset of this level's best time.
    ASL A
    ADC ta_level
    TAY
    LDA #0
    STA ta_new
    LDA ta_best,Y
    CMP #TA_NONE
    BEQ @better
    LDA ta_min        ; Compare minutes, seconds, frames.
    CMP ta_best,Y
    BCC @better
    BNE @report
    LDA ta_sec
    CMP ta_best+1,Y
    BCC @better
    BNE @report
    LDA ta_frm
    CMP ta_best+2,Y
    BCS @report
@better:
    LDA ta_min
    STA ta_best,Y
    LDA ta_sec
    STA ta_best+1,Y
    LDA ta_frm
    STA ta_best+2,Y
    LDA #1
    STA ta_new
@report:
    STY ta_slot
    LDA #<event_time_text
    LDX #>event_time_text
    JSR dbg_print
    LDA ta_min
    LDX ta_sec
    LDY ta_frm
    JSR print_time
    LDA #<event_best_text
    LDX #>event_best_text
    JSR dbg_print
    LDY ta_slot
    LDA ta_best+1,Y
    TAX
    LDA ta_best+2,Y
    PHA
    LDA ta_best,Y
    STA tmp4
    PLA
    TAY
    LDA tmp4
    JSR print_time
    LDA ta_new
    BEQ @line
    LDA #<event_new_text
    LDX #>event_new_text
    JSR dbg_print
@line:
    JSR dbg_newline
    LDA #0
    STA next_pending
    LDA #2            ; enter_end_screen draws the times.
    STA end_score
    LDA #<time_texts
    LDX #>time_texts
    JSR enter_end_screen
    LDA #SONG_WIN
    JMP music_play

; Debug port " m:ss:ff" for A = minutes, X = seconds, Y = frames.
print_time:
    STY tmp5
    STX tmp4
    PHA
    LDA #' '
    STA DEBUG_PORT
    PLA
    CLC
    ADC #'0'
    STA DEBUG_PORT
    LDA #':'
    STA DEBUG_PORT
    LDA tmp4
    JSR @pair
    LDA #':'
    STA DEBUG_PORT
    LDA tmp5
@pair:
    JSR split_decimal
    PHA
    TXA
    CLC
    ADC #'0'
    STA DEBUG_PORT
    PLA
    CLC
    ADC #'0'
    STA DEBUG_PORT
    RTS

; Rendering off: the time and the best time as "M:SS:FF", and NEW BEST!.
draw_times:
    LDA #>($2000 + 13 * 32 + 15)
    STA PPUADDR
    LDA #<($2000 + 13 * 32 + 15)
    STA PPUADDR
    LDA ta_min
    LDX ta_sec
    LDY ta_frm
    JSR write_time
    LDA #>($2000 + 16 * 32 + 15)
    STA PPUADDR
    LDA #<($2000 + 16 * 32 + 15)
    STA PPUADDR
    LDY ta_slot
    LDA ta_best+1,Y
    TAX
    LDA ta_best+2,Y
    PHA
    LDA ta_best,Y
    STA tmp4
    PLA
    TAY
    LDA tmp4
    JSR write_time
    LDA ta_new
    BEQ @done
    LDA #<text_new_best
    STA ptr0
    LDA #>text_new_best
    STA ptr0+1
    JMP draw_text
@done:
    RTS

; PPUDATA "M:SS:FF" for A = minutes, X = seconds, Y = frames.
write_time:
    STY tmp5
    STX tmp4
    CLC
    ADC #'0' - $20
    STA PPUDATA
    LDA #':' - $20
    STA PPUDATA
    LDA tmp4
    JSR @pair
    LDA #':' - $20
    STA PPUDATA
    LDA tmp5
@pair:
    JSR split_decimal
    PHA
    TXA
    CLC
    ADC #'0' - $20
    STA PPUDATA
    PLA
    CLC
    ADC #'0' - $20
    STA PPUDATA
    RTS

time_texts:
    .word text_ta_title, text_ta_time, text_ta_best, 0
text_ta_title:
    .byte >($2000 + 9 * 32 + 10), <($2000 + 9 * 32 + 10)
    .byte "TIME ATTACK", 0
text_ta_time:
    .byte >($2000 + 13 * 32 + 9), <($2000 + 13 * 32 + 9)
    .byte "TIME", 0
text_ta_best:
    .byte >($2000 + 16 * 32 + 9), <($2000 + 16 * 32 + 9)
    .byte "BEST", 0
text_new_best:
    .byte >($2000 + 20 * 32 + 11), <($2000 + 20 * 32 + 11)
    .byte "NEW BEST!", 0
event_time_attack_text:
    .byte "TIME ATTACK ", 0
event_time_text:
    .byte "TIME", 0
event_best_text:
    .byte " BEST", 0
event_new_text:
    .byte " NEW", 0
