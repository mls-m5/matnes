; Rostbit: controller and recorded attract-demo input.
; Copyright (c) Mattias Lasersköld. All rights reserved.

; The pad is read in the demo too: Start there ends the demo, and the title
; then sees a fresh Start press and begins a game.
read_input:
    LDA buttons
    STA prev_buttons
    LDA #1
    STA JOY1
    LDA #0
    STA JOY1
    LDX #8
@bit:
    LDA JOY1
    LSR A
    ROL buttons
    DEX
    BNE @bit
    LDA demo_mode
    BEQ @edges
    LDA buttons
    AND #BTN_START
    BEQ @script
    LDA #1
    STA demo_done
@script:
    JSR demo_input
@edges:
    LDA prev_buttons
    EOR #$FF
    AND buttons
    STA pressed
    RTS

; demo_script: pairs (buttons, frames); frames = 0 ends the demo.
demo_input:
    LDY #1
    LDA (demo_ptr),Y
    BEQ @end
    DEY
    LDA (demo_ptr),Y
    STA buttons
    INC demo_timer
    LDA demo_timer
    LDY #1
    CMP (demo_ptr),Y
    BNE @done
    LDA #0
    STA demo_timer
    CLC
    LDA demo_ptr
    ADC #2
    STA demo_ptr
    BCC @done
    INC demo_ptr+1
@done:
    RTS
@end:
    LDA #0
    STA buttons
    LDA #1
    STA demo_done
    RTS
