; Rostbit: title screen and attract demo start.
; Copyright (c) Mattias Lasersköld. All rights reserved.

TITLE_DEMO_DELAY = 150 ; Frames before the attract demo starts.

enter_title:
    JSR music_stop
    LDA #0
    JSR load_level    ; Level 1's palette for the title.
    LDA #0
    STA state
    STA demo_mode
    STA demo_done
    STA cam_lo
    STA cam_hi
    STA title_timer
    LDA #CTRL_BASE
    STA scroll_ctrl
    JSR render_off
    JSR hide_sprites
    JSR load_palette
    JSR clear_nametables
    LDA #$23
    STA PPUADDR
    LDA #$C0
    STA PPUADDR
    LDA #$FF          ; Palette 3 everywhere.
    LDX #64
@attributes:
    STA PPUDATA
    DEX
    BNE @attributes
    LDX #0
@text:
    LDA title_texts,X
    STA ptr0
    LDA title_texts+1,X
    STA ptr0+1
    TXA
    PHA
    JSR draw_text
    PLA
    TAX
    INX
    INX
    CPX #8
    BNE @text
    JSR render_on
    LDA #<event_title
    LDX #>event_title
    JMP dbg_print

title_update:
    LDA pressed
    AND #BTN_START
    BNE @start
    INC title_timer
    LDA title_timer
    CMP #TITLE_DEMO_DELAY
    BNE @done
    LDA #1
    STA demo_mode
    LDA #<demo_script
    STA demo_ptr
    LDA #>demo_script
    STA demo_ptr+1
    LDA #0
    STA demo_timer
@start:
    JMP start_game
@done:
    RTS

title_texts:
    .word text_name, text_story, text_start, text_owner
text_name:
    .byte >($2000 + 8 * 32 + 12), <($2000 + 8 * 32 + 12)
    .byte "ROSTBIT", 0
text_story:
    .byte >($2000 + 11 * 32 + 7), <($2000 + 11 * 32 + 7)
    .byte "A MINE HAS AWOKEN", 0
text_start:
    .byte >($2000 + 16 * 32 + 10), <($2000 + 16 * 32 + 10)
    .byte "PRESS START", 0
text_owner:
    .byte >($2000 + 24 * 32 + 5), <($2000 + 24 * 32 + 5)
    .byte "(C) MATTIAS LASERSK[LD", 0 ; '[' is drawn as an O with dots.

; End screens (state 2): level clear, the won game and the game over. Text
; and the score; Start or a few seconds lead on.
END_SCREEN_FRAMES = 240 ; Counted every second frame.
; After the boss (level clear, Start leads to the next level) or at the last
; level's exit (the game is won, Start leads to the title).
enter_level_end:
    LDA level
    CLC
    ADC #1
    CMP #LEVEL_COUNT
    BCS @won
    STA next_pending
    LDA level         ; Texts of the level just cleared.
    ASL A
    TAY
    LDA clear_texts,Y
    LDX clear_texts+1,Y
    JMP @show
@won:
    LDA #0
    STA next_pending
    LDA #<victory_texts
    LDX #>victory_texts
@show:
    JSR enter_end_screen
    LDA #SONG_WIN
    JMP music_play

enter_game_over:
    LDA #0
    STA next_pending
    LDA #<game_over_texts
    LDX #>game_over_texts
    JMP enter_end_screen

; A/X = list of text records (draw_text format), ended by a zero word.
enter_end_screen:
    STA ptr1
    STX ptr1+1
    JSR music_stop
    LDA #2
    STA state
    LDA #0
    STA cam_lo
    STA cam_hi
    STA title_timer
    LDA #CTRL_BASE
    STA scroll_ctrl
    JSR render_off
    JSR hide_sprites
    JSR load_palette
    JSR clear_nametables
    LDA #$23
    STA PPUADDR
    LDA #$C0
    STA PPUADDR
    LDA #$FF          ; Palette 3 everywhere.
    LDX #64
@attributes:
    STA PPUDATA
    DEX
    BNE @attributes
    LDY #0
@text:
    LDA (ptr1),Y
    STA ptr0
    INY
    LDA (ptr1),Y
    STA ptr0+1
    INY
    ORA ptr0
    BEQ @score
    TYA
    PHA
    JSR draw_text
    PLA
    TAY
    JMP @text
@score:
    LDA #>($2000 + 17 * 32 + 16)
    STA PPUADDR
    LDA #<($2000 + 17 * 32 + 16)
    STA PPUADDR
    LDX #0
@digits:
    LDA score,X
    CLC
    ADC #'0' - $20
    STA PPUDATA
    INX
    CPX #6
    BNE @digits
    JMP render_on

victory_update:
    LDA pressed
    AND #BTN_START
    BNE @title
    LDA frame
    AND #1
    BNE @done
    INC title_timer
    LDA title_timer
    CMP #END_SCREEN_FRAMES
    BNE @done
@title:
    LDA next_pending
    BEQ @to_title
    JMP next_level
@to_title:
    JMP enter_title
@done:
    RTS

clear_texts:
    .word clear1_texts, clear2_texts
clear1_texts:
    .word text_drill, text_clear1, text_score, 0
clear2_texts:
    .word text_reached, text_clear2, text_score, 0
victory_texts:
    .word text_core, text_quiet, text_score, 0
game_over_texts:
    .word text_game_over, text_score, 0
text_drill:
    .byte >($2000 + 10 * 32 + 5), <($2000 + 10 * 32 + 5)
    .byte "YOU STOPPED THE DRILL!", 0
text_clear1:
    .byte >($2000 + 13 * 32 + 9), <($2000 + 13 * 32 + 9)
    .byte "LEVEL 1 CLEAR", 0
text_reached:
    .byte >($2000 + 10 * 32 + 5), <($2000 + 10 * 32 + 5)
    .byte "YOU REACHED THE CORE!", 0
text_clear2:
    .byte >($2000 + 13 * 32 + 9), <($2000 + 13 * 32 + 9)
    .byte "LEVEL 2 CLEAR", 0
text_core:
    .byte >($2000 + 10 * 32 + 3), <($2000 + 10 * 32 + 3)
    .byte "YOU SWITCHED OFF THE CORE!", 0
text_quiet:
    .byte >($2000 + 13 * 32 + 5), <($2000 + 13 * 32 + 5)
    .byte "THE MINE SLEEPS AGAIN", 0
text_game_over:
    .byte >($2000 + 11 * 32 + 11), <($2000 + 11 * 32 + 11)
    .byte "GAME OVER", 0
text_score:
    .byte >($2000 + 17 * 32 + 10), <($2000 + 17 * 32 + 10)
    .byte "SCORE", 0
