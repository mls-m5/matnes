; SPDX-License-Identifier: CC0-1.0
; TROM latency: original matnes test program, no game code or assets.
;
; The whole screen turns white while A is held on pad 1 and black otherwise.
; Like most games, the NMI first updates the picture from the state of the
; previous frame and only then reads the pad: on hardware a press becomes
; visible in the second picture after it. Point a camera at a TV and press A
; to measure the real display chain; matnes's own pipeline (and run-ahead,
; which removes those game frames) is measured by test/latency_test.cpp.
;
; RAM: $10 = last pad 1 read (A in bit 7), $11 = NMI counter.
; Blargg RAM protocol: status 0 and "latency / Passed" once running.

PPUCTRL = $2000
PPUMASK = $2001
PPUSTATUS = $2002
PPUSCROLL = $2005
PPUADDR = $2006
PPUDATA = $2007
JOY1 = $4016

PAD = $10
FRAME = $11
BLACK = $0F
WHITE = $30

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
    LDA #0
    STA $6004
    STA PPUCTRL
    STA PPUMASK
    STA PAD
    STA FRAME
    BIT PPUSTATUS
@vblank1:
    BIT PPUSTATUS
    BPL @vblank1
@vblank2:
    BIT PPUSTATUS
    BPL @vblank2

    LDA #$3F            ; Backdrop black to start with.
    STA PPUADDR
    LDA #$00
    STA PPUADDR
    LDA #BLACK
    STA PPUDATA

    LDX #0
@text:
    LDA text_pass,X
    STA $6004,X
    BEQ @passed
    INX
    JMP @text
@passed:
    LDA #0
    STA $6000

    BIT PPUSTATUS
@vblank3:
    BIT PPUSTATUS
    BPL @vblank3
    LDA #0
    STA PPUSCROLL
    STA PPUSCROLL
    LDA #%10000000      ; NMI on.
    STA PPUCTRL
    LDA #%00001010      ; Background on (all backdrop: CHR-RAM is empty).
    STA PPUMASK
main:
    JMP main

nmi:
    PHA
    TXA
    PHA
    INC FRAME
    ; Vblank work first, from the previous frame's state (as games do).
    LDA #$3F
    STA PPUADDR
    LDA #$00
    STA PPUADDR
    LDA PAD
    BMI @white
    LDA #BLACK
    JMP @store
@white:
    LDA #WHITE
@store:
    STA PPUDATA
    LDA #$00            ; v back to the nametable for the next picture.
    STA PPUADDR
    STA PPUADDR
    STA PPUSCROLL
    STA PPUSCROLL
    LDA #%10000000
    STA PPUCTRL
    ; Then the game logic: read pad 1 for the next frame.
    LDA #1
    STA JOY1
    LDA #0
    STA JOY1
    LDX #8
@bit:
    LDA JOY1
    LSR A
    ROL PAD
    DEX
    BNE @bit
    PLA
    TAX
    PLA
irq:
    RTI

text_pass:
    .byte "latency\n\nPassed\n", 0

.org $FFFA
.word nmi, reset, irq
