; SPDX-License-Identifier: CC0-1.0
; TROM controller: original matnes test program, no game code or assets.
;
; Shows the buttons held on both standard pads: under "P1"/"P2" each label
; (A B SL ST U D L R) has a box that turns green while the button is held.
; Holding B on pad 1 moves the orange sprite right one pixel per frame.
; NROM-128 with CHR-RAM; tiles and a small font are uploaded at reset.
;
; RAM results (for CTest replays):
;   $10 pad 1, $11 pad 2: last read, A in bit 7 ... Right in bit 0
;   $12 NMI (frame) counter, $13 sprite X (starts at 120)
; Blargg RAM protocol ($6000..): self-check of the pad shift registers, then
; status 0 and "controller / Passed". The program keeps running after that.
;   2: pad 1 did not read back 1 after its eight buttons
;   3: pad 2 did not read back 1 after its eight buttons

PPUCTRL = $2000
PPUMASK = $2001
PPUSTATUS = $2002
PPUSCROLL = $2005
PPUADDR = $2006
PPUDATA = $2007
OAMDMA = $4014
JOY1 = $4016
JOY2 = $4017

PAD1 = $10
PAD2 = $11
FRAME = $12
SPRITE_X = $13
TEMP = $14
POINTER = $15            ; Two bytes.
OAM = $0200

TILE_ON = 1
TILE_OFF = 2
TILE_SPRITE = 3
ROW1 = $2000 + 9 * 32 + 8   ; Pad 1 boxes, every third column.
ROW2 = $2000 + 13 * 32 + 8  ; Pad 2 boxes.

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
    STA FRAME
    LDA #120
    STA SPRITE_X
    BIT PPUSTATUS
@vblank1:
    BIT PPUSTATUS
    BPL @vblank1
@vblank2:
    BIT PPUSTATUS
    BPL @vblank2

; Self-check: after eight buttons a standard pad returns 1.
    LDA #1
    STA JOY1
    LDA #0
    STA JOY1
    LDX #8
@skip:
    LDA JOY1
    LDA JOY2
    DEX
    BNE @skip
    LDA JOY1
    AND #1
    BNE @pad2
    LDA #2
    JMP fail
@pad2:
    LDA JOY2
    AND #1
    BNE upload
    LDA #3
    JMP fail

; Tiles 1..3 at $0010: ON (solid colour 3), OFF (colour 2 box), sprite (colour 3).
upload:
    LDA #$00
    STA PPUADDR
    LDA #$10
    STA PPUADDR
    LDX #0
@tiles:
    LDA tiles,X
    STA PPUDATA
    INX
    CPX #48
    BNE @tiles

; Font: each glyph goes to tile = its ASCII code (plane 0 rows, plane 1 zero).
    LDA #<glyphs
    STA POINTER
    LDA #>glyphs
    STA POINTER+1
@glyph:
    LDY #0
    LDA (POINTER),Y
    BEQ @font_done
    STA TEMP
    LSR A
    LSR A
    LSR A
    LSR A
    STA PPUADDR
    LDA TEMP
    ASL A
    ASL A
    ASL A
    ASL A
    STA PPUADDR
@row:
    INY
    LDA (POINTER),Y
    STA PPUDATA
    CPY #8
    BNE @row
    LDA #0
    LDX #8
@plane1:
    STA PPUDATA
    DEX
    BNE @plane1
    CLC
    LDA POINTER
    ADC #9
    STA POINTER
    LDA POINTER+1
    ADC #0
    STA POINTER+1
    JMP @glyph
@font_done:

; Nametable: 960 spaces, then 64 attribute zeros.
    LDA #$20
    STA PPUADDR
    LDA #$00
    STA PPUADDR
    LDA #' '
    LDX #0
    LDY #4
@clear:
    STA PPUDATA
    INX
    BNE @clear
    DEY
    BNE @clear
    LDA #$23
    STA PPUADDR
    LDA #$C0
    STA PPUADDR
    LDA #0
    LDX #64
@attributes:
    STA PPUDATA
    DEX
    BNE @attributes

    LDX #0
@strings:
    LDA strings,X        ; High byte of the address, 0 ends the list.
    BEQ @strings_done
    STA PPUADDR
    INX
    LDA strings,X
    STA PPUADDR
    INX
@chars:
    LDA strings,X
    INX
    CMP #0
    BEQ @strings
    STA PPUDATA
    JMP @chars
@strings_done:

    LDA #$3F
    STA PPUADDR
    LDA #$00
    STA PPUADDR
    LDX #0
@palette:
    LDA palette,X
    STA PPUDATA
    INX
    CPX #32
    BNE @palette

; OAM page: sprite 0 is the mover, the rest hidden below the screen.
    LDA #$FF
    LDX #0
@hide:
    STA OAM,X
    INX
    BNE @hide
    LDA #150
    STA OAM
    LDA #TILE_SPRITE
    STA OAM+1
    LDA #0
    STA OAM+2
    LDA SPRITE_X
    STA OAM+3

    LDX #0
@pass_text:
    LDA text_pass,X
    STA $6004,X
    BEQ @pass_done
    INX
    JMP @pass_text
@pass_done:
    LDA #0
    STA $6000

    BIT PPUSTATUS
@vblank3:
    BIT PPUSTATUS
    BPL @vblank3
    LDA #0
    STA PPUSCROLL
    STA PPUSCROLL
    LDA #%10000000      ; NMI on, all tables at $0000.
    STA PPUCTRL
    LDA #%00011110      ; Background and sprites, including the left column.
    STA PPUMASK
main:
    JMP main

fail:
    PHA
    LDX #0
@text:
    LDA text_fail,X
    STA $6004,X
    BEQ @done
    INX
    JMP @text
@done:
    PLA
    STA $6000
@hang:
    JMP @hang

; ---- NMI: one frame of work -------------------------------------------------
nmi:
    PHA
    TXA
    PHA
    TYA
    PHA
    INC FRAME
    LDA #>OAM
    STA OAMDMA

    LDA #>ROW1
    STA PPUADDR
    LDA #<ROW1
    STA PPUADDR
    LDA PAD1
    JSR draw_pad
    LDA #>ROW2
    STA PPUADDR
    LDA #<ROW2
    STA PPUADDR
    LDA PAD2
    JSR draw_pad

    LDA #0
    STA PPUSCROLL
    STA PPUSCROLL
    LDA #%10000000
    STA PPUCTRL

    JSR read_pads
    LDA PAD1
    AND #%01000000      ; B on pad 1.
    BEQ @still
    INC SPRITE_X
@still:
    LDA SPRITE_X
    STA OAM+3
    PLA
    TAY
    PLA
    TAX
    PLA
irq:
    RTI

; A = pad bits (A first in bit 7). Writes ON/OFF boxes three columns apart.
draw_pad:
    STA TEMP
    LDX #8
@button:
    ASL TEMP
    LDA #TILE_OFF
    BCC @put
    LDA #TILE_ON
@put:
    STA PPUDATA
    DEX
    BEQ @end
    LDA #' '
    STA PPUDATA
    STA PPUDATA
    JMP @button
@end:
    RTS

read_pads:
    LDA #1
    STA JOY1
    LDA #0
    STA JOY1
    LDX #8
@bit:
    LDA JOY1
    LSR A
    ROL PAD1
    LDA JOY2
    LSR A
    ROL PAD2
    DEX
    BNE @bit
    RTS

; ---- Data -------------------------------------------------------------------
tiles:
    .byte $FF, $FF, $FF, $FF, $FF, $FF, $FF, $FF, $FF, $FF, $FF, $FF, $FF, $FF, $FF, $FF
    .byte $00, $00, $00, $00, $00, $00, $00, $00, $FF, $81, $81, $81, $81, $81, $81, $FF
    .byte $FF, $FF, $FF, $FF, $FF, $FF, $FF, $FF, $FF, $FF, $FF, $FF, $FF, $FF, $FF, $FF

glyphs:
    .byte 'A', $70, $88, $88, $F8, $88, $88, $88, $00
    .byte 'B', $F0, $88, $88, $F0, $88, $88, $F0, $00
    .byte 'C', $70, $88, $80, $80, $80, $88, $70, $00
    .byte 'D', $F0, $88, $88, $88, $88, $88, $F0, $00
    .byte 'E', $F8, $80, $80, $F0, $80, $80, $F8, $00
    .byte 'L', $80, $80, $80, $80, $80, $80, $F8, $00
    .byte 'N', $88, $C8, $A8, $98, $88, $88, $88, $00
    .byte 'O', $70, $88, $88, $88, $88, $88, $70, $00
    .byte 'P', $F0, $88, $88, $F0, $80, $80, $80, $00
    .byte 'R', $F0, $88, $88, $F0, $A0, $90, $88, $00
    .byte 'S', $78, $80, $80, $70, $08, $08, $F0, $00
    .byte 'T', $F8, $20, $20, $20, $20, $20, $20, $00
    .byte 'U', $88, $88, $88, $88, $88, $88, $70, $00
    .byte '1', $20, $60, $20, $20, $20, $20, $70, $00
    .byte '2', $70, $88, $08, $30, $40, $80, $F8, $00
    .byte 0

; Address (high, low) then text, zero-terminated; a zero high byte ends.
strings:
    .byte >($2000 + 4 * 32 + 11), <($2000 + 4 * 32 + 11), "CONTROLLER", 0
    .byte >($2000 + 8 * 32 + 4), <($2000 + 8 * 32 + 4), "P1  A  B  SL ST U  D  L  R", 0
    .byte >($2000 + 12 * 32 + 4), <($2000 + 12 * 32 + 4), "P2  A  B  SL ST U  D  L  R", 0
    .byte 0

palette:
    .byte $0F, $30, $10, $2A, $0F, $30, $10, $2A, $0F, $30, $10, $2A, $0F, $30, $10, $2A
    .byte $0F, $16, $27, $27, $0F, $16, $27, $27, $0F, $16, $27, $27, $0F, $16, $27, $27

text_pass:
    .byte "controller\n\nPassed\n", 0
text_fail:
    .byte "controller\n\nFailed\n", 0

.org $FFFA
.word nmi, reset, irq
