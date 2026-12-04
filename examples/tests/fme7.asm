; SPDX-License-Identifier: CC0-1.0
; TROM fme7: original matnes test program for mapper 69 (Sunsoft FME-7).
; Build: matnes-png2chr fme7_chr.png -o fme7.chr
;        matnes-asm fme7.asm -o fme7.nes --fme7 128 --chr fme7.chr
; Run:   matnes-check blargg --rom fme7.nes --board fme7 --region ntsc
;
; Checks (blargg protocol at $6000, text at $6004; debug port lines):
;   2: PRG windows $8000/$A000/$C000 show the selected bank at both ends
;   3: $6000 as ROM shows the bank; as RAM it keeps data; disabled RAM is
;      write protected
;   4: CHR 1 KiB slot 0 reads back banks 4-7 through $2007
;   5: the CPU-cycle IRQ fires after ~$1000 cycles (counted in a loop)
; Then the screen splits: an NMI-armed IRQ near scanline 160 stops the
; horizontal scroll and switches CHR slots 0-3 from the font (banks 0-3) to
; striped banks 4-7, so the text in the lower part turns into stripes.

PPUCTRL = $2000
PPUMASK = $2001
PPUSTATUS = $2002
PPUSCROLL = $2005
PPUADDR = $2006
PPUDATA = $2007
FME7_COMMAND = $8000
FME7_PARAMETER = $A000
CTRL = %10000000          ; NMI on, all tables at $0000.
SPLIT_CYCLES = $5000      ; NMI (line 241) to about line 160 on NTSC.

frame = $00
irq_count = $01
irq_split = $02           ; 0: test handler, 1: split-screen handler.
status = $03
ptr = $04

; --- Switchable banks: first byte = bank, last byte = bank XOR $FF --------
.segment "BANK0"
.org $8000
.byte 0
.org $9FFF
.byte $FF
.segment "BANK1"
.org $8000
.byte 1
.org $9FFF
.byte $FE
.segment "BANK2"
.org $8000
.byte 2
.org $9FFF
.byte $FD
.segment "BANK3"
.org $8000
.byte 3
.org $9FFF
.byte $FC
.segment "BANK4"
.org $8000
.byte 4
.org $9FFF
.byte $FB
.segment "BANK5"
.org $8000
.byte 5
.org $9FFF
.byte $FA
.segment "BANK6"
.org $8000
.byte 6
.org $9FFF
.byte $F9
.segment "BANK14"
.org $8000
.byte 14
.org $9FFF
.byte $F1

.segment "CODE"
.org $E000
reset:
    SEI
    CLD
    LDX #$FF
    TXS
    LDA #$40              ; No APU frame IRQ: only the mapper may interrupt.
    STA $4017
    LDA #0
    STA PPUCTRL
    STA PPUMASK
    STA irq_split
    LDA #$08              ; $6000 = RAM, enabled.
    STA FME7_COMMAND
    LDA #$C0
    STA FME7_PARAMETER
    LDA #$80
    STA $6000
    LDA #$DE
    STA $6001
    LDA #$B0
    STA $6002
    LDA #$61
    STA $6003
    LDA #0
    STA $6004
    BIT PPUSTATUS
@vblank1:
    BIT PPUSTATUS
    BPL @vblank1
@vblank2:
    BIT PPUSTATUS
    BPL @vblank2

; Check 2: every window shows the bank at offset 0 and $1FFF.
    LDA #2
    STA status
    LDY #0
prg_bank:
    LDX #0
prg_window:
    TXA                   ; Command 9/A/B selects window X.
    CLC
    ADC #$09
    STA FME7_COMMAND
    LDA bank_list,Y
    STA FME7_PARAMETER
    STY $14
    LDA #0
    STA ptr
    LDA window_high,X
    STA ptr+1
    LDY #0
    LDA (ptr),Y           ; Window start.
    STA $10
    LDA ptr+1
    CLC
    ADC #$1F
    STA ptr+1
    LDY #$FF
    LDA (ptr),Y           ; Window start + $1FFF.
    STA $11
    LDY $14
    LDA bank_list,Y
    CMP $10
    BNE fail_jump
    EOR #$FF
    CMP $11
    BNE fail_jump
    INX
    CPX #3
    BNE prg_window
    INY
    CPY #8
    BNE prg_bank
    JMP check3
fail_jump:
    JMP fail

; Check 3: $6000 ROM, RAM and write protection.
check3:
    LDA #3
    STA status
    LDA #$08
    STA FME7_COMMAND
    LDA #$05              ; ROM bank 5 at $6000.
    STA FME7_PARAMETER
    LDA $6000
    STA $12
    LDA #$C0              ; Back to RAM.
    STA FME7_PARAMETER
    LDA $12
    CMP #5
    BNE fail_jump
    LDA #$5A
    STA $7FF0
    LDA #$40              ; RAM selected but disabled: writes ignored.
    STA FME7_PARAMETER
    LDA #$11
    STA $7FF0
    LDA #$C0
    STA FME7_PARAMETER
    LDA $7FF0
    CMP #$5A
    BNE fail_jump

; Check 4: CHR slot 0 ($0000) reads back banks 4-7.
    LDA #4
    STA status
    LDX #4
chr_bank:
    LDA #0
    STA FME7_COMMAND
    STX FME7_PARAMETER
    LDA #0
    STA PPUADDR
    STA PPUADDR
    LDA PPUDATA          ; Buffered read: discard.
    LDA PPUDATA
    STA $13
    CPX $13
    BNE fail_jump
    INX
    CPX #8
    BNE chr_bank

; Check 5: IRQ after $1000 CPU cycles; the loop takes 10 cycles per pass.
    LDA #5
    STA status
    LDA #$0E
    STA FME7_COMMAND
    LDA #$00
    STA FME7_PARAMETER
    LDA #$0F
    STA FME7_COMMAND
    LDA #$10
    STA FME7_PARAMETER
    LDA #0
    STA irq_count
    LDX #0
    LDY #0
    LDA #$0D
    STA FME7_COMMAND
    LDA #$81
    STA FME7_PARAMETER
    CLI
irq_wait:
    LDA irq_count
    BNE irq_done
    INX
    BNE irq_wait
    INY
    JMP irq_wait
irq_done:
    SEI
    CPY #1                ; ~410 passes: Y = 1, X about 150.
    BNE fail_jump2
    CPX #120
    BCC fail_jump2
    CPX #180
    BCS fail_jump2

; All passed: report, then show the split screen.
    LDX #0
pass_text:
    LDA text_pass,X
    STA $6004,X
    BEQ pass_done
    INX
    JMP pass_text
pass_done:
    LDA #0
    STA $6000
    JMP display

fail_jump2:
    JMP fail

fail:
    LDX #0
fail_text:
    LDA text_fail,X
    STA $6004,X
    BEQ fail_done
    INX
    JMP fail_text
fail_done:
    LDA status
    STA $6000
    JMP display

; --- Split-screen display ---------------------------------------------------
display:
    LDA #0
    STA PPUMASK
    LDA #$3F
    STA PPUADDR
    LDA #$00
    STA PPUADDR
    LDX #0
@palette:
    LDA palette,X
    STA PPUDATA
    INX
    CPX #4
    BNE @palette
    LDA #$20              ; Clear nametable 0 and its attributes.
    STA PPUADDR
    LDA #$00
    STA PPUADDR
    LDX #0
    LDY #4
@clear:
    STA PPUDATA
    INX
    BNE @clear
    DEY
    BNE @clear
    LDX #0
@lines:
    LDA screen_text,X
    BEQ @shown
    STA PPUADDR
    INX
    LDA screen_text,X
    STA PPUADDR
    INX
@chars:
    LDA screen_text,X
    INX
    CMP #0
    BEQ @lines
    SEC
    SBC #$20
    STA PPUDATA
    JMP @chars
@shown:
    LDA #$20              ; Result line from the blargg status.
    STA PPUADDR
    LDA #$C4
    STA PPUADDR
    LDX #0
    LDA $6000
    BEQ @result
    LDX #result_fail - result_pass
@result:
    LDA result_pass,X
    BEQ @resulted
    SEC
    SBC #$20
    STA PPUDATA
    INX
    JMP @result
@resulted:
    LDA #1
    STA irq_split
    LDA #CTRL
    STA PPUCTRL
    LDA #%00001010        ; Background on, including the left 8 pixels.
    STA PPUMASK
    CLI
idle:
    JMP idle

nmi:
    PHA
    TXA
    PHA
    INC frame
    LDA #CTRL
    STA PPUCTRL
    LDA frame
    STA PPUSCROLL
    LDA #0
    STA PPUSCROLL
    LDX #0                ; CHR slots 0-3 = font banks 0-3.
@font:
    STX FME7_COMMAND
    STX FME7_PARAMETER
    INX
    CPX #4
    BNE @font
    LDA #$0E
    STA FME7_COMMAND
    LDA #<SPLIT_CYCLES
    STA FME7_PARAMETER
    LDA #$0F
    STA FME7_COMMAND
    LDA #>SPLIT_CYCLES
    STA FME7_PARAMETER
    LDA #$0D
    STA FME7_COMMAND
    LDA #$81
    STA FME7_PARAMETER
    PLA
    TAX
    PLA
    RTI

irq:
    PHA
    TXA
    PHA
    LDA #$0D              ; Acknowledge and stop the counter.
    STA FME7_COMMAND
    LDA #$00
    STA FME7_PARAMETER
    INC irq_count
    LDA irq_split
    BEQ @done
    LDA #0                ; Lower part: no horizontal scroll ...
    STA PPUSCROLL
    STA PPUSCROLL
    LDX #0                ; ... and CHR slots 0-3 = striped banks 4-7.
@stripes:
    STX FME7_COMMAND
    TXA
    CLC
    ADC #4
    STA FME7_PARAMETER
    INX
    CPX #4
    BNE @stripes
@done:
    PLA
    TAX
    PLA
    RTI

bank_list:
    .byte 0, 1, 2, 3, 4, 5, 6, 14
window_high:
    .byte $80, $A0, $C0
palette:
    .byte $0F, $00, $10, $30
text_pass:
    .byte "fme7\n\nPassed\n", 0
text_fail:
    .byte "fme7\n\nFailed\n", 0
result_pass:
    .byte "PRG $6000 CHR IRQ: PASSED", 0
result_fail:
    .byte "A CHECK FAILED: SEE $6000", 0
; Records: PPU address (high, low), text, 0. A 0 high byte ends the list.
screen_text:
    .byte $20, $84
    .ascii "FME-7 MAPPER 69 TEST"
    .byte 0
    .byte $21, $04
    .ascii "TOP SCROLLS, CHR BANKS 0-3"
    .byte 0
    .byte $22, $C4
    .ascii "BELOW THE IRQ SPLIT:"
    .byte 0
    .byte $23, $04
    .ascii "CHR BANKS 4-7, NO SCROLL"
    .byte 0
    .byte 0

.org $FFFA
.word nmi, reset, irq
