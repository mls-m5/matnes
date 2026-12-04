; Rostbit: a small sound driver. Music on pulse 2 (lead) and the triangle
; (bass), sound effects on pulse 1 and noise, so effects never cut the music.
; sound_update runs once per NMI; the game only writes the request bytes and
; calls music_play / music_stop / music_pause.
; Copyright (c) Mattias Lasersköld. All rights reserved.

SQ1_VOL = $4000
SQ1_SWEEP = $4001
SQ1_LO = $4002
SQ1_HI = $4003
SQ2_VOL = $4004
SQ2_SWEEP = $4005
SQ2_LO = $4006
SQ2_HI = $4007
TRI_LINEAR = $4008
TRI_LO = $400A
TRI_HI = $400B
NOISE_VOL = $400C
NOISE_LO = $400E
NOISE_HI = $400F
SND_CHN = $4015

SILENT = $30           ; Constant volume 0, length counter halted.
LEAD_DUTY = $70        ; 25 % duty, halt, constant volume (| volume).
LEAD_VOLUME = 10
LEAD_FLOOR = 5         ; The lead fades to this volume during a note.

; A = SFX_* (sound.inc). Pulse effects replace a running pulse effect, noise
; effects a running noise effect.
play_sfx:
    TAY
    LDA sfx_channel,Y
    BNE @noise
    STY sfx_req_p
    RTS
@noise:
    STY sfx_req_n
    RTS

; Reset: channels on, sweeps off, silence.
sound_init:
    LDA #$0F
    STA SND_CHN
    LDA #$08          ; Sweep off; negate keeps low notes from being muted.
    STA SQ1_SWEEP
    STA SQ2_SWEEP
    LDA #0
    STA mus_on
    STA sp_left
    STA sn_left
    JMP sound_silence

sound_silence:
    LDA #SILENT
    STA SQ1_VOL
    STA SQ2_VOL
    STA NOISE_VOL
    LDA #$80          ; Linear counter 0 on the next reload: triangle quiet.
    STA TRI_LINEAR
    STA TRI_HI
    RTS

; A = SONG_*: starts it from the beginning.
music_play:
    TAX
    LDA #0
    STA mus_on        ; The NMI leaves the music alone while it is set up.
    LDA song_tempo,X
    STA mus_tempo
    TXA
    ASL A
    TAX
    LDA song_lead,X
    STA mus_ptr0
    STA mus_start0
    LDA song_lead+1,X
    STA mus_ptr0+1
    STA mus_start0+1
    LDA song_bass,X
    STA mus_ptr1
    STA mus_start1
    LDA song_bass+1,X
    STA mus_ptr1+1
    STA mus_start1+1
    LDA #1
    STA mus_wait0
    STA mus_wait1
    STA mus_on
    RTS

music_stop:
    LDA #0
    STA mus_on
music_quiet:
    LDA #SILENT
    STA SQ2_VOL
    LDA #$80
    STA TRI_LINEAR
    STA TRI_HI
    RTS

; Pause keeps the place in the song; resume continues from there.
music_pause:
    LDA #0
    STA mus_on
    JMP music_quiet

music_resume:
    LDA mus_start0+1  ; Only if a song was playing.
    BEQ @done
    LDA #1
    STA mus_on
@done:
    RTS

sound_update:
    LDA sfx_req_p
    BEQ @pulse
    ASL A
    TAX
    LDA sfx_data,X
    STA sp_ptr
    LDA sfx_data+1,X
    STA sp_ptr+1
    LDY #0
    LDA (sp_ptr),Y
    STA sp_left
    INC sp_ptr        ; Skip the frame count.
    BNE @pulse_new
    INC sp_ptr+1
@pulse_new:
    LDA #$FF
    STA sp_hi
    LDA #0
    STA sfx_req_p
@pulse:
    LDA sp_left
    BEQ @noise_req
    LDY #0
    LDA (sp_ptr),Y
    STA SQ1_VOL
    INY
    LDA (sp_ptr),Y
    STA SQ1_LO
    INY
    LDA (sp_ptr),Y
    CMP sp_hi         ; Writing $4003 restarts the phase: only on change.
    BEQ @pulse_next
    STA sp_hi
    STA SQ1_HI
@pulse_next:
    CLC
    LDA sp_ptr
    ADC #3
    STA sp_ptr
    BCC @pulse_left
    INC sp_ptr+1
@pulse_left:
    DEC sp_left
    BNE @noise_req
    LDA #SILENT
    STA SQ1_VOL
@noise_req:
    LDA sfx_req_n
    BEQ @noise
    ASL A
    TAX
    LDA sfx_data,X
    STA sn_ptr
    LDA sfx_data+1,X
    STA sn_ptr+1
    LDY #0
    LDA (sn_ptr),Y
    STA sn_left
    INC sn_ptr
    BNE @noise_new
    INC sn_ptr+1
@noise_new:
    LDA #$08
    STA NOISE_HI      ; Load the length counter once.
    LDA #0
    STA sfx_req_n
@noise:
    LDA sn_left
    BEQ @music
    LDY #0
    LDA (sn_ptr),Y
    STA NOISE_VOL
    INY
    LDA (sn_ptr),Y
    STA NOISE_LO
    CLC
    LDA sn_ptr
    ADC #3
    STA sn_ptr
    BCC @noise_left
    INC sn_ptr+1
@noise_left:
    DEC sn_left
    BNE @music
    LDA #SILENT
    STA NOISE_VOL
@music:
    LDA mus_on
    BEQ @done
    JSR music_lead
    LDA mus_on
    BEQ @done
    JMP music_bass
@done:
    RTS

; Lead: next note when the wait runs out, otherwise a slow fade.
music_lead:
    DEC mus_wait0
    BEQ @next
    LDA frame
    AND #3
    BNE @done
    LDA mus_vol
    CMP #LEAD_FLOOR + 1
    BCC @done
    DEC mus_vol
    LDA mus_vol
    ORA #LEAD_DUTY
    STA SQ2_VOL
@done:
    RTS
@next:
    LDY #0
    LDA (mus_ptr0),Y
    CMP #NOTE_LOOP
    BNE @not_loop
    LDA mus_start0
    STA mus_ptr0
    LDA mus_start0+1
    STA mus_ptr0+1
    JMP @next
@not_loop:
    CMP #NOTE_END
    BNE @note
    JMP music_stop
@note:
    STA snd_t0
    INY
    LDA (mus_ptr0),Y
    JSR ticks_to_frames
    STA mus_wait0
    CLC
    LDA mus_ptr0
    ADC #2
    STA mus_ptr0
    BCC @play
    INC mus_ptr0+1
@play:
    LDX snd_t0
    BNE @tone
    LDA #SILENT
    STA SQ2_VOL
    RTS
@tone:
    JSR note_period
    STA SQ2_LO
    STY SQ2_HI
    LDA #LEAD_VOLUME
    STA mus_vol
    ORA #LEAD_DUTY
    STA SQ2_VOL
    RTS

music_bass:
    DEC mus_wait1
    BNE @done
    LDY #0
@next:
    LDA (mus_ptr1),Y
    CMP #NOTE_LOOP
    BNE @not_loop
    LDA mus_start1
    STA mus_ptr1
    LDA mus_start1+1
    STA mus_ptr1+1
    JMP @next
@not_loop:
    CMP #NOTE_END
    BNE @note
    JMP music_stop
@note:
    STA snd_t0
    INY
    LDA (mus_ptr1),Y
    JSR ticks_to_frames
    STA mus_wait1
    CLC
    LDA mus_ptr1
    ADC #2
    STA mus_ptr1
    BCC @play
    INC mus_ptr1+1
@play:
    LDX snd_t0
    BNE @tone
    LDA #$80
    STA TRI_LINEAR
    STA TRI_HI
@done:
    RTS
@tone:
    JSR note_period
    STA TRI_LO
    LDA #$FF          ; Linear counter held: the note sounds until changed.
    STA TRI_LINEAR
    STY TRI_HI
    RTS

; X = note (1..): A = period low, Y = period high for this region.
note_period:
    DEX
    LDA snd_pal
    BNE @pal
    LDY period_hi_ntsc,X
    LDA period_lo_ntsc,X
    RTS
@pal:
    LDY period_hi_pal,X
    LDA period_lo_pal,X
    RTS

; A = ticks: A = ticks * mus_tempo frames.
ticks_to_frames:
    TAX
    LDA #0
@add:
    CLC
    ADC mus_tempo
    DEX
    BNE @add
    RTS

; Counts loop iterations (11 cycles each) over one frame to tell PAL (about
; 3020) from NTSC (about 2710); needs NMIs on. Sets snd_pal.
REGION_SPLIT = 2864
detect_region:
    LDA frame
@sync:
    CMP frame
    BEQ @sync
    LDA frame
    LDX #0
    LDY #0
@count:
    INX
    BNE @same
    INY
@same:
    CMP frame
    BEQ @count
    CPX #<REGION_SPLIT ; Y:X >= REGION_SPLIT: the longer PAL frame.
    TYA
    SBC #>REGION_SPLIT
    LDA #0
    BCC @store
    LDA #1
@store:
    STA snd_pal
    RTS
