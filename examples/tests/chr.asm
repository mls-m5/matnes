; SPDX-License-Identifier: CC0-1.0
; TROM chr: original matnes test program for ASM5, no game code or assets.
; NROM-256 with CHR-ROM. Shows the 16 tiles of examples/tests/chr.png in one
; row of the background. Build:
;   matnes-png2chr examples/tests/chr.png -o chr.chr
;   matnes-asm examples/tests/chr.asm -o chr.nes --nrom 256 --chr chr.chr

PPUCTRL = $2000
PPUMASK = $2001
PPUSTATUS = $2002
PPUSCROLL = $2005
PPUADDR = $2006
PPUDATA = $2007
ROW_ADDRESS = $2000 + 14 * 32 + 8 ; Nametable row 14, column 8.

.org $8000
reset:
    SEI
    CLD
    LDX #$FF
    TXS
    LDA #0
    STA PPUCTRL
    STA PPUMASK
    BIT PPUSTATUS
@vblank1:
    BIT PPUSTATUS
    BPL @vblank1
@vblank2:
    BIT PPUSTATUS
    BPL @vblank2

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

    LDA #>ROW_ADDRESS
    STA PPUADDR
    LDA #<ROW_ADDRESS
    STA PPUADDR
    LDX #0
@tiles:
    STX PPUDATA
    INX
    CPX #16
    BNE @tiles

    LDA #0
    STA PPUSCROLL
    STA PPUSCROLL
    LDA #%00001010 ; Background on, including the left 8 pixels.
    STA PPUMASK
idle:
    JMP idle

nmi:
irq:
    RTI

palette:
    .byte $0F, $16, $2A, $30

.org $FFFA
.word nmi, reset, irq
