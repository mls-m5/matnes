; SPDX-License-Identifier: CC0-1.0
; TROM pal-ntsc: original matnes test program. Measures CPU cycles per frame
; between two NMIs and shows the region and frame rate it implies:
; about 29780 cycles = NTSC (60 Hz), about 33248 = PAL (50 Hz).
; Build: matnes-png2chr font.png -o font.chr
;        matnes-asm pal-ntsc.asm -o pal-ntsc.nes --chr font.chr
; Result: blargg protocol ($6000 status 0 when the count matches either
; region, 2 otherwise; text at $6004), the same lines on screen and on the
; matnes debug port.

PPUCTRL = $2000
PPUMASK = $2001
PPUSTATUS = $2002
PPUSCROLL = $2005
PPUADDR = $2006
PPUDATA = $2007
DEBUG_PORT = $401B

nmi_flag = $00
iter_lo = $01             ; 10-cycle loop passes between two NMIs.
iter_hi = $02
num_lo = $03
num_hi = $04
digits = $05              ; 5 ASCII digits.
text_pos = $0A            ; Write index into the $6004 text.
pal = $0B

.org $C000
reset:
    SEI
    CLD
    LDX #$FF
    TXS
    LDA #$40
    STA $4017
    LDA #0
    STA PPUCTRL
    STA PPUMASK
    LDA #$80
    STA $6000
    LDA #$DE
    STA $6001
    LDA #$B0
    STA $6002
    LDA #$61
    STA $6003
    BIT PPUSTATUS
@vblank1:
    BIT PPUSTATUS
    BPL @vblank1
@vblank2:
    BIT PPUSTATUS
    BPL @vblank2
    LDA #$80              ; NMI on.
    STA PPUCTRL
    LDA #0
    STA nmi_flag
@sync:
    LDA nmi_flag          ; Start right after an NMI.
    BEQ @sync

; Count passes of a 10-cycle loop until the next NMI.
    LDA #0
    STA nmi_flag
    TAX
    TAY
measure:
    LDA nmi_flag          ; 3
    BNE measured          ; 2
    INX                   ; 2
    BNE measure           ; 3
    INY
    JMP measure
measured:
    STX iter_lo
    STY iter_hi

; Cycles = passes * 10, plus 5 for each INY/JMP after 256 passes.
    LDA iter_lo
    STA num_lo
    LDA iter_hi
    STA num_hi
    ASL num_lo            ; * 2
    ROL num_hi
    LDA num_lo
    LDX num_hi
    ASL num_lo            ; * 8
    ROL num_hi
    ASL num_lo
    ROL num_hi
    CLC
    ADC num_lo            ; * 10
    STA num_lo
    TXA
    ADC num_hi
    STA num_hi
    LDA iter_hi           ; + 5 cycles per INY/JMP detour.
    ASL A
    ASL A
    CLC
    ADC iter_hi
    CLC
    ADC num_lo
    STA num_lo
    BCC @counted
    INC num_hi
@counted:

; Region from the count: NTSC 29000..30999, PAL 32500..33999.
    LDA #0
    STA pal
    LDA num_hi
    CMP #>29000
    BCC bad_count
    CMP #>31000
    BCC report
    CMP #>32500
    BCC bad_count
    CMP #>34000
    BCS bad_count
    LDA #1
    STA pal
    JMP report
bad_count:
    LDA #2
    STA $6000             ; Status set last, after the text below.
    LDA #$FF
    STA pal

report:
    JSR to_decimal
    LDA #0
    STA text_pos
    LDX #0
    JSR append            ; "pal-ntsc\n\nREGION "
    LDX #<(region_ntsc - texts)
    LDA pal
    BEQ @region
    LDX #<(region_pal - texts)
    CMP #1
    BEQ @region
    LDX #<(region_unknown - texts)
@region:
    JSR append
    LDX #<(cycles_label - texts)
    JSR append
    LDX #0
@digit:
    LDA digits,X
    JSR put_char
    INX
    CPX #5
    BNE @digit
    LDX #<(rate_60 - texts)
    LDA pal
    BEQ @rate
    LDX #<(rate_50 - texts)
    CMP #1
    BEQ @rate
    LDX #<(rate_none - texts)
@rate:
    JSR append
    LDX #<(passed - texts)
    LDA pal
    BPL @verdict
    LDX #<(failed - texts)
@verdict:
    JSR append
    LDX text_pos
    LDA #0
    STA $6004,X
    LDA pal
    BMI show
    LDA #0
    STA $6000

; Show the text on screen: one line per "\n", from row 6.
show:
    LDA #0
    STA PPUMASK
    LDA #$3F
    STA PPUADDR
    LDA #$00
    STA PPUADDR
    LDA #$0F
    STA PPUDATA
    LDA #$30
    STA PPUDATA
    STA PPUDATA
    STA PPUDATA
    LDA #$20
    STA PPUADDR
    LDA #$00
    STA PPUADDR
    LDX #0
    LDY #4
    LDA #0
@clear:
    STA PPUDATA
    INX
    BNE @clear
    DEY
    BNE @clear
    LDA #$20              ; Row 6, column 4 = $20C4; each line adds 32.
    STA num_hi
    LDA #$C4
    STA num_lo
    LDX #0
@line:
    LDA num_hi
    STA PPUADDR
    LDA num_lo
    STA PPUADDR
@char:
    LDA $6004,X
    BEQ @done
    INX
    CMP #$0A
    BEQ @newline
    CMP #$61              ; Lower case to upper case for the font.
    BCC @upper
    SEC
    SBC #$20
@upper:
    SEC
    SBC #$20
    STA PPUDATA
    JMP @char
@newline:
    LDA num_lo
    CLC
    ADC #32
    STA num_lo
    BCC @line
    INC num_hi
    JMP @line
@done:
    LDA #0
    STA PPUSCROLL
    STA PPUSCROLL
    LDA #$80
    STA PPUCTRL
    LDA #%00001010
    STA PPUMASK
idle:
    JMP idle

; Appends the zero-terminated text at texts+X to $6004 and the debug port.
append:
    LDA texts,X
    BEQ @end
    JSR put_char
    INX
    JMP append
@end:
    RTS

put_char:
    STY num_hi            ; num_* are free again once the digits exist.
    LDY text_pos
    STA $6004,Y
    STA DEBUG_PORT
    INC text_pos
    LDY num_hi
    RTS

; num_hi:num_lo -> digits (5 ASCII characters).
to_decimal:
    LDX #0
@place:
    LDA #'0'
    STA digits,X
@subtract:
    LDA num_lo
    SEC
    SBC power_lo,X
    TAY
    LDA num_hi
    SBC power_hi,X
    BCC @next
    STA num_hi
    STY num_lo
    INC digits,X
    JMP @subtract
@next:
    INX
    CPX #5
    BNE @place
    RTS

nmi:
    INC nmi_flag
irq:
    RTI

power_lo:
    .byte <10000, <1000, <100, <10, <1
power_hi:
    .byte >10000, >1000, >100, >10, >1
texts:
    .byte "pal-ntsc\n\nREGION ", 0
region_ntsc:
    .byte "NTSC\n", 0
region_pal:
    .byte "PAL\n", 0
region_unknown:
    .byte "UNKNOWN\n", 0
cycles_label:
    .byte "CPU CYCLES/FRAME ", 0
rate_60:
    .byte "\nFRAME RATE 60 HZ\n", 0
rate_50:
    .byte "\nFRAME RATE 50 HZ\n", 0
rate_none:
    .byte "\nFRAME RATE ?\n", 0
passed:
    .byte "\nPassed\n", 0
failed:
    .byte "\nFailed\n", 0

.org $FFFA
.word nmi, reset, irq
