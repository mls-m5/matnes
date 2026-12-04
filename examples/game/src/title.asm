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
    STA time_attack
    STA menu_cursor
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
    CPX #12
    BNE @text
    JSR render_on
    LDA #SONG_TITLE
    JSR music_play
    LDA #<event_title
    LDX #>event_title
    JMP dbg_print

; Title menu: PLAY, TIME ATTACK LEVEL n, PASSWORD. Up/down or Select move
; the cursor, left/right choose the time attack level, Start picks. Without
; input the attract demo starts after TITLE_DEMO_DELAY frames.
MENU_ITEMS = 3
title_update:
    LDA pressed
    BEQ @idle
    LDA #0            ; Any press restarts the demo countdown.
    STA title_timer
@idle:
    LDA pressed
    AND #BTN_DOWN | BTN_SELECT
    BEQ @not_down
    INC menu_cursor
    LDA menu_cursor
    CMP #MENU_ITEMS
    BCC @not_down
    LDA #0
    STA menu_cursor
@not_down:
    LDA pressed
    AND #BTN_UP
    BEQ @not_up
    DEC menu_cursor
    BPL @not_up
    LDA #MENU_ITEMS - 1
    STA menu_cursor
@not_up:
    LDA menu_cursor   ; Left/right: the time attack level.
    CMP #1
    BNE @start_check
    LDA pressed
    AND #BTN_RIGHT
    BEQ @not_right
    LDA ta_level
    CMP #LEVEL_COUNT - 1
    BCS @not_right
    INC ta_level
@not_right:
    LDA pressed
    AND #BTN_LEFT
    BEQ @start_check
    LDA ta_level
    BEQ @start_check
    DEC ta_level
@start_check:
    LDA pressed
    AND #BTN_START
    BEQ @countdown
    LDA menu_cursor
    BEQ @play
    CMP #1
    BEQ @time
    JMP enter_password
@time:
    JMP start_time_attack
@countdown:
    INC title_timer
    LDA title_timer
    CMP #TITLE_DEMO_DELAY
    BNE @draw
    LDA #1
    STA demo_mode
    LDA #<demo_script
    STA demo_ptr
    LDA #>demo_script
    STA demo_ptr+1
    LDA #0
    STA demo_timer
@play:
    JMP start_game
@draw:
    LDA #0            ; The cursor (a spark) and the level digit as sprites.
    STA oam_ptr
    STA oam_full
    LDA #PAL_WARM
    STA spr_attr
    LDA #MENU_X - 16
    STA spr_x
    LDA menu_cursor
    ASL A
    ASL A
    ASL A
    ASL A
    CLC
    ADC #MENU_Y - 1
    STA spr_y
    LDA #TILE_SPARK
    JSR put_sprite
    LDA #MENU_Y + 16 - 1
    STA spr_y
    LDA #(7 + 18) * 8
    STA spr_x
    LDA ta_level
    CLC
    ADC #TILE_DIGIT_0 + 1
    JSR put_sprite
    JMP oam_finish

MENU_X = 7 * 8        ; Menu text column 7, rows 15, 17, 19.
MENU_Y = 15 * 8

title_texts:
    .word text_name, text_story, text_play, text_time, text_password, text_owner
text_name:
    .byte >($2000 + 8 * 32 + 12), <($2000 + 8 * 32 + 12)
    .byte "ROSTBIT", 0
text_story:
    .byte >($2000 + 11 * 32 + 7), <($2000 + 11 * 32 + 7)
    .byte "A MINE HAS AWOKEN", 0
text_play:
    .byte >($2000 + 15 * 32 + 7), <($2000 + 15 * 32 + 7)
    .byte "PLAY", 0
text_time:
    .byte >($2000 + 17 * 32 + 7), <($2000 + 17 * 32 + 7)
    .byte "TIME ATTACK LEVEL", 0
text_password:
    .byte >($2000 + 19 * 32 + 7), <($2000 + 19 * 32 + 7)
    .byte "PASSWORD", 0
text_owner:
    .byte >($2000 + 24 * 32 + 5), <($2000 + 24 * 32 + 5)
    .byte "(C) MATTIAS LASERSK[LD", 0 ; '[' is drawn as an O with dots.

; End screens (state 2): level clear (with the next level's password), the
; won game, the credits and the game over. Text and the score; Start or a few
; seconds lead on.
END_SCREEN_FRAMES = 240 ; Counted every second frame.
; After the boss (level clear, Start leads to the next level) or at the last
; level's exit (the game is won, Start leads to the title).
enter_level_end:
    LDA time_attack
    BEQ @story
    JMP enter_time_result
@story:
    LDA level
    CLC
    ADC #1
    CMP #LEVEL_COUNT
    BCS @won
    LDA #1            ; The next level follows.
    STA next_pending
    LDA level         ; Texts of the level just cleared.
    ASL A
    TAY
    LDA clear_texts,Y
    LDX clear_texts+1,Y
    JMP @show
@won:
    LDA #2            ; The credits follow the won game.
    STA next_pending
    LDA #<victory_texts
    LDX #>victory_texts
@show:
    LDY #1
    STY end_score
    JSR enter_end_screen
    LDA #SONG_WIN
    JMP music_play

enter_game_over:
    LDA #0
    STA next_pending
    LDA #1
    STA end_score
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
    LDA end_score
    BEQ @shown
    CMP #2
    BNE @digits_at
    JSR draw_times
    JMP @shown
@digits_at:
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
@shown:
    JMP render_on

; After the won game: who made it, then the title.
enter_credits:
    LDA #0
    STA next_pending
    STA end_score
    LDA #<credits_texts
    LDX #>credits_texts
    JSR enter_end_screen
    LDA #SONG_TITLE
    JMP music_play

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
    CMP #2
    BEQ @credits
    JMP next_level
@credits:
    JMP enter_credits
@to_title:
    JMP enter_title
@done:
    RTS

clear_texts:
    .word clear1_texts, clear2_texts, clear3_texts
clear1_texts:
    .word text_drill, text_clear1, text_score, text_pw2, 0
clear2_texts:
    .word text_reached, text_clear2, text_score, text_pw3, 0
clear3_texts:
    .word text_core, text_clear3, text_score, text_pw4, 0
credits_texts:
    .word text_name_credits, text_by, text_owner_credits, text_matnes, text_thanks, 0
victory_texts:
    .word text_escaped, text_sun, text_score, 0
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
text_pw2:
    .byte >($2000 + 21 * 32 + 9), <($2000 + 21 * 32 + 9)
    .byte "PASSWORD BOOT", 0
text_pw3:
    .byte >($2000 + 21 * 32 + 9), <($2000 + 21 * 32 + 9)
    .byte "PASSWORD GLOW", 0
text_pw4:
    .byte >($2000 + 21 * 32 + 9), <($2000 + 21 * 32 + 9)
    .byte "PASSWORD DUST", 0
text_clear3:
    .byte >($2000 + 13 * 32 + 9), <($2000 + 13 * 32 + 9)
    .byte "LEVEL 3 CLEAR", 0
text_escaped:
    .byte >($2000 + 10 * 32 + 5), <($2000 + 10 * 32 + 5)
    .byte "YOU ESCAPED THE MINE!", 0
text_sun:
    .byte >($2000 + 13 * 32 + 4), <($2000 + 13 * 32 + 4)
    .byte "BITT SEES THE SUN AGAIN", 0
text_name_credits:
    .byte >($2000 + 6 * 32 + 12), <($2000 + 6 * 32 + 12)
    .byte "ROSTBIT", 0
text_by:
    .byte >($2000 + 10 * 32 + 11), <($2000 + 10 * 32 + 11)
    .byte "A GAME BY", 0
text_owner_credits:
    .byte >($2000 + 12 * 32 + 7), <($2000 + 12 * 32 + 7)
    .byte "MATTIAS LASERSK[LD", 0
text_matnes:
    .byte >($2000 + 16 * 32 + 8), <($2000 + 16 * 32 + 8)
    .byte "MADE WITH MATNES", 0
text_thanks:
    .byte >($2000 + 20 * 32 + 6), <($2000 + 20 * 32 + 6)
    .byte "THANKS FOR PLAYING!", 0
text_core:
    .byte >($2000 + 10 * 32 + 3), <($2000 + 10 * 32 + 3)
    .byte "YOU SWITCHED OFF THE CORE!", 0
    .byte "THE MINE SLEEPS AGAIN", 0
text_game_over:
    .byte >($2000 + 11 * 32 + 11), <($2000 + 11 * 32 + 11)
    .byte "GAME OVER", 0
text_score:
    .byte >($2000 + 17 * 32 + 10), <($2000 + 17 * 32 + 10)
    .byte "SCORE", 0
