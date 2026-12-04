; SPDX-License-Identifier: CC0-1.0
; TROM apu: original matnes test program, no game code or assets.
;
; Self-checks the APU from the CPU side, then plays one tone per channel and a
; C major scale on pulse 1 (NTSC periods; on PAL the pitch is ~6 % lower).
; Result uses the blargg RAM protocol so `matnes-check blargg` and CTest can
; read it: $6001-6003 = DE B0 61, $6000 = $80 while running, then 0 = pass or
; the failing check number; zero-terminated text at $6004.
;   2: $4015 does not report the four loaded length counters
;   3: $4015 still reports lengths after disabling all channels
;   4: frame IRQ flag never set in 4-step mode
;   5: reading $4015 did not acknowledge the frame IRQ flag
;   6: frame IRQ flag set while inhibited ($4017 = $40)
; The screen lists the checks and shows the result when the scale ends.
; Timing uses the frame IRQ flag as a 60 Hz (PAL 50 Hz) tick; CPU IRQs stay
; masked, so no handler is involved.

.org $C000
reset:
    SEI
    CLD
    LDX #$FF
    TXS
    LDA #$80
    STA $6000
    LDA #$DE
    STA $6001
    LDA #$B0
    STA $6002
    LDA #$61
    STA $6003
    LDA #$00
    STA $6004
    STA $4017
    JSR show_screen

; Check 2: enable all four tone channels and load their length counters.
    LDA #$0F
    STA $4015
    LDA #$30
    STA $4000
    STA $4004
    STA $400C
    LDA #$80
    STA $4008
    LDA #$08
    STA $4003
    STA $4007
    STA $400B
    STA $400F
    LDA $4015
    AND #$0F
    CMP #$0F
    BEQ check3
    LDA #$02
    JMP fail

; Check 3: disabling clears every length counter at once.
check3:
    LDA #$00
    STA $4015
    LDA $4015
    AND #$0F
    BEQ check4
    LDA #$03
    JMP fail

; Check 4: 4-step mode raises the frame IRQ flag within ~30000 cycles.
check4:
    LDA #$00
    STA $4017
    LDA $4015
    LDY #$28
wait_outer:
    LDX #$00
wait_inner:
    LDA $4015
    AND #$40
    BNE check5
    DEX
    BNE wait_inner
    DEY
    BNE wait_outer
    LDA #$04
    JMP fail

; Check 5: that read acknowledged the flag.
check5:
    LDA $4015
    AND #$40
    BEQ check6
    LDA #$05
    JMP fail

; Check 6: with $4017 bit 6 set the flag never appears (~65000 cycles).
check6:
    LDA #$40
    STA $4017
    LDY #$14
inhibit_outer:
    LDX #$00
inhibit_inner:
    LDA $4015
    AND #$40
    BNE inhibit_fail
    DEX
    BNE inhibit_inner
    DEY
    BNE inhibit_outer
    JMP music
inhibit_fail:
    LDA #$06
    JMP fail

; Tones: pulse 1, pulse 2, triangle and noise in turn, then the scale.
music:
    LDA #$00
    STA $4017
    LDA #$0F
    STA $4015
    LDA #$BF
    STA $4000
    LDA #$FD
    STA $4002
    LDA #$00
    STA $4003
    JSR wait_note
    LDA #$30
    STA $4000
    LDA #$7F
    STA $4004
    LDA #$FD
    STA $4006
    LDA #$00
    STA $4007
    JSR wait_note
    LDA #$30
    STA $4004
    LDA #$FF
    STA $4008
    LDA #$FD
    STA $400A
    LDA #$00
    STA $400B
    JSR wait_note
    LDA #$80
    STA $4008
    LDA #$3A
    STA $400C
    LDA #$08
    STA $400E
    LDA #$00
    STA $400F
    JSR wait_note
    LDA #$30
    STA $400C

    LDY #$00
scale:
    LDA #$BF
    STA $4000
    LDA scale_low,Y
    STA $4002
    LDA scale_high,Y
    STA $4003
    JSR wait_note
    INY
    CPY #$08
    BNE scale
    LDA #$30
    STA $4000
    LDA #$00
    STA $4015

pass:
    LDX #$00
pass_text:
    LDA text_pass,X
    STA $6004,X
    BEQ pass_done
    INX
    JMP pass_text
pass_done:
    LDA #$00
    STA $6000
    LDA #<result_pass
    LDX #>result_pass
    JSR show_result
done:
    JMP done

; A = failing check number.
fail:
    PHA
    LDX #$00
fail_text:
    LDA text_fail,X
    STA $6004,X
    BEQ fail_done
    INX
    JMP fail_text
fail_done:
    PLA
    STA $6000
    LDA #<result_fail
    LDX #>result_fail
    JSR show_result
    JMP done

; Screen: what is tested and played (CC0 font in CHR-ROM, background only).
show_screen:
    BIT TROM_PPUSTATUS
@vblank1:
    BIT TROM_PPUSTATUS
    BPL @vblank1
@vblank2:
    BIT TROM_PPUSTATUS
    BPL @vblank2
    LDA #0
    STA TROM_PPUCTRL
    STA TROM_PPUMASK
    JSR trom_clear
    LDA #<screen_palette
    LDX #>screen_palette
    JSR trom_palette
    LDA #<screen_text
    LDX #>screen_text
    JSR trom_text
render:
    LDA #0
    STA TROM_PPUSCROLL
    STA TROM_PPUSCROLL
    LDA #%00001010
    STA TROM_PPUMASK
    RTS

; A/X = one text record, drawn in vblank with rendering briefly off.
show_result:
    PHA
@vblank:
    BIT TROM_PPUSTATUS
    BPL @vblank
    LDA #0
    STA TROM_PPUMASK
    PLA
    JSR trom_text
    JMP render

; Wait 8 frame-counter periods (~0.13 s).
wait_note:
    LDX #$08
wait_tick:
    LDA $4015
    AND #$40
    BEQ wait_tick
    DEX
    BNE wait_tick
    RTS

nmi:
irq:
    RTI

; C4 D4 E4 F4 G4 A4 B4 C5 for NTSC: t = 1789773 / (16 f) - 1.
scale_low:
    .byte $AB, $7C, $52, $3F, $1C, $FD, $E1, $D5
scale_high:
    .byte $01, $01, $01, $01, $01, $00, $00, $00
screen_palette:
    .byte $0F, $00, $10, $30, $0F, $00, $10, $30, $0F, $00, $10, $30, $0F, $00, $10, $30
    .byte $0F, $00, $10, $30, $0F, $00, $10, $30, $0F, $00, $10, $30, $0F, $00, $10, $30
screen_text:
    .byte $20, $84
    .ascii "APU TEST"
    .byte 0
    .byte $20, $E4
    .ascii "CHECKS: LENGTH STATUS"
    .byte 0
    .byte $21, $04
    .ascii "        FRAME IRQ"
    .byte 0
    .byte $21, $44
    .ascii "PLAYS:  PULSE 1  PULSE 2"
    .byte 0
    .byte $21, $64
    .ascii "        TRIANGLE  NOISE"
    .byte 0
    .byte $21, $84
    .ascii "        C MAJOR SCALE"
    .byte 0
    .byte 0
result_pass:
    .byte $22, $24
    .ascii "RESULT: PASSED"
    .byte 0, 0
result_fail:
    .byte $22, $24
    .ascii "RESULT: FAILED  SEE $6000"
    .byte 0, 0
text_pass:
    .byte "apu\n\nPassed\n", 0
text_fail:
    .byte "apu\n\nFailed\n", 0

.include "../lib/trom.asm"

.segment "CHR"
.org $0000
.incbin "font.chr"
.segment "CODE"

.org $FFFA
.word nmi, reset, irq
