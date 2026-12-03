; SPDX-License-Identifier: CC0-1.0
; Original synthetic NROM example for matnes. No game code or assets.
; After five program CPU cycles, $0010 contains $42.

.org $C123
reset:
    LDA #$42
    STA $10
loop:
    JMP loop
interrupt:
    RTI

.org $FFFA
.word interrupt, reset, interrupt
