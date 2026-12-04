; Rostbit: the password screen (state 3), reached with Select on the title.
; Four letters as sprites: up/down change the letter under the blinking
; cursor, left/right move it, Start checks the word, B goes back. The level
; clear screens show the password of the next level.
; Copyright (c) Mattias Lasersköld. All rights reserved.

PW_LENGTH = 4
PW_X = 112            ; Letters at x 112..143, sprite top y 112.
PW_Y = 111
TILE_LETTER_A = $D0

; Per level (from level 2): the password as letter numbers 0-25.
pw_words:
    .byte 1, 14, 14, 19   ; BOOT: level 2, The Magnet Halls.
    .byte 6, 11, 14, 22   ; GLOW: level 3, The Core.
    .byte 3, 20, 18, 19   ; DUST: level 4, The Collapse.
PW_WORD_COUNT = 3

enter_password:
    LDA #0
    STA end_score
    STA pw_cursor
    LDX #PW_LENGTH - 1
@clear:
    STA pw_letters,X
    DEX
    BPL @clear
    LDA #<password_texts
    LDX #>password_texts
    JSR enter_end_screen  ; Draws the text and sets state 2 ...
    LDA #3                ; ... which the password screen replaces.
    STA state
    LDA #SONG_TITLE
    JSR music_play
    LDA #<event_password_text
    LDX #>event_password_text
    JMP dbg_print

password_update:
    LDA pressed
    AND #BTN_B
    BEQ @not_back
    JMP enter_title
@not_back:
    LDA pressed
    AND #BTN_START
    BEQ @edit
    JMP password_check
@edit:
    LDX pw_cursor
    LDA pressed
    AND #BTN_UP
    BEQ @not_up
    INC pw_letters,X
    LDA pw_letters,X
    CMP #26
    BCC @not_up
    LDA #0
    STA pw_letters,X
@not_up:
    LDA pressed
    AND #BTN_DOWN
    BEQ @not_down
    DEC pw_letters,X
    BPL @not_down
    LDA #25
    STA pw_letters,X
@not_down:
    LDA pressed
    AND #BTN_RIGHT
    BEQ @not_right
    CPX #PW_LENGTH - 1
    BEQ @not_right
    INC pw_cursor
@not_right:
    LDA pressed
    AND #BTN_LEFT
    BEQ @draw
    CPX #0
    BEQ @draw
    DEC pw_cursor
@draw:
    LDA #0
    STA oam_ptr
    STA oam_full
    LDA #PAL_WARM
    STA spr_attr
    LDA #PW_Y
    STA spr_y
    LDX #0
@letter:
    TXA
    ASL A
    ASL A
    ASL A
    CLC
    ADC #PW_X
    STA spr_x
    CPX pw_cursor     ; The cursor's letter blinks.
    BNE @show
    LDA frame
    AND #16
    BNE @next
@show:
    LDA pw_letters,X
    CLC
    ADC #TILE_LETTER_A
    JSR put_sprite
@next:
    INX
    CPX #PW_LENGTH
    BNE @letter
    JMP oam_finish

; Start: the level of a matching word, with full lives and the magnet boots.
password_check:
    LDY #0            ; Offset in pw_words.
    LDA #1
    STA tmp4          ; Level index (0-based) of that word.
@word:
    LDX #0
@compare:
    LDA pw_letters,X
    CMP pw_words,Y
    BNE @next_word
    INY
    INX
    CPX #PW_LENGTH
    BNE @compare
    LDA #<event_password_ok_text
    LDX #>event_password_ok_text
    JSR dbg_print
    LDA #1
    STA state
    JSR new_game
    LDA #1
    STA boots
    LDA tmp4
    JSR begin_level
    JMP event_level
@next_word:
    TYA               ; Skip to the next word.
    AND #$FC
    CLC
    ADC #PW_LENGTH
    TAY
    INC tmp4
    LDA tmp4
    CMP #PW_WORD_COUNT + 1
    BNE @word
    LDA #SFX_CLANK
    JSR play_sfx
    LDA #<event_password_wrong_text
    LDX #>event_password_wrong_text
    JMP dbg_print

password_texts:
    .word text_enter, text_keys, text_keys2, text_keys3, 0
text_enter:
    .byte >($2000 + 9 * 32 + 9), <($2000 + 9 * 32 + 9)
    .byte "ENTER PASSWORD", 0
text_keys:
    .byte >($2000 + 18 * 32 + 8), <($2000 + 18 * 32 + 8)
    .byte "UP,DOWN: LETTER", 0
text_keys2:
    .byte >($2000 + 20 * 32 + 8), <($2000 + 20 * 32 + 8)
    .byte "LEFT,RIGHT: MOVE", 0
text_keys3:
    .byte >($2000 + 22 * 32 + 7), <($2000 + 22 * 32 + 7)
    .byte "START: OK  B: BACK", 0
event_password_text:
    .byte "PASSWORD\n", 0
event_password_ok_text:
    .byte "PASSWORD OK\n", 0
event_password_wrong_text:
    .byte "PASSWORD WRONG\n", 0
