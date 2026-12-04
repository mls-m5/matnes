; Rostbit: title screen and attract demo start.
; Copyright (c) Mattias Lasersköld. All rights reserved.

TITLE_DEMO_DELAY = 150 ; Frames before the attract demo starts.

enter_title:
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
    .byte >($2000 + 11 * 32 + 6), <($2000 + 11 * 32 + 6)
    .byte "EN GRUVA HAR VAKNAT", 0
text_start:
    .byte >($2000 + 16 * 32 + 10), <($2000 + 16 * 32 + 10)
    .byte "TRYCK START", 0
text_owner:
    .byte >($2000 + 24 * 32 + 5), <($2000 + 24 * 32 + 5)
    .byte "(C) MATTIAS LASERSK[LD", 0 ; '[' is drawn as an O with dots.
