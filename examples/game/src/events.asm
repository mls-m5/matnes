; Rostbit: attract demo script and debug-port event lines. The game events
; also start their sound effects here.
; Copyright (c) Mattias Lasersköld. All rights reserved.

; "JUMP k X=xxxx Y=yy" with k = tmp0 (G ground, C coyote, B buffered).
event_jump:
    LDA #SFX_JUMP
    JSR play_sfx
    LDA #<event_jump_text
    LDX #>event_jump_text
    JSR dbg_print
    LDA tmp0
    STA DEBUG_PORT
    JSR print_position
    JMP dbg_newline

; "LAND X=xxxx Y=yy PEAK=yy"
event_land:
    LDA #<event_land_text
    LDX #>event_land_text
    JSR dbg_print
    JSR print_position
    LDA #<event_peak_text
    LDX #>event_peak_text
    JSR dbg_print
    LDA peak_y
    JSR dbg_hex
    LDA py_lo
    STA peak_y
    JMP dbg_newline

; "EDGE X=xxxx Y=yy": walked off a ledge; coyote time starts.
event_edge:
    LDA #<event_edge_text
    LDX #>event_edge_text
    JSR dbg_print
    JSR print_position
    JMP dbg_newline

event_pit:
    LDA #<event_pit_text
    LDX #>event_pit_text
    JSR dbg_print
    JSR print_position
    JMP dbg_newline

; "END X=xxxx Y=yy CAM=xxxx"
event_end:
    LDA #<event_end_text
    LDX #>event_end_text
    JSR dbg_print
    JSR print_position
    LDA #<event_cam_text
    LDX #>event_cam_text
    JSR dbg_print
    LDA cam_hi
    JSR dbg_hex
    LDA cam_lo
    JSR dbg_hex
    JMP dbg_newline

; "FIRE k X=xxxx Y=yy" with k = S (spark) or C (charged); X = shot slot.
event_fire:
    LDA #SFX_SPARK
    LDY SHOT_KIND,X
    CPY #SHOT_SPARK
    BEQ @sound
    LDA #SFX_CHARGED
@sound:
    JSR play_sfx
    STX tmp4
    LDA #<event_fire_text
    LDX #>event_fire_text
    JSR dbg_print
    LDX tmp4
    LDY SHOT_KIND,X
    LDA shot_letters,Y
    STA DEBUG_PORT
    LDA #<event_x_text
    LDX #>event_x_text
    JSR dbg_print
    LDX tmp4
    LDA SHOT_XH,X
    JSR dbg_hex
    LDA SHOT_XL,X
    JSR dbg_hex
    LDA #<event_y_text
    LDX #>event_y_text
    JSR dbg_print
    LDX tmp4
    LDA SHOT_Y,X
    JSR dbg_hex
    JSR dbg_newline
    LDX tmp4
    RTS

; "HIT k HP=hh": actor act_i was hit and survives.
event_hit:
    LDA #SFX_HIT
    JSR play_sfx
    LDA #<event_hit_text
    LDX #>event_hit_text
    JSR dbg_print
    JSR print_actor_letter
    LDA #<event_hp_text
    LDX #>event_hp_text
    JSR dbg_print
    LDX act_i
    LDA ACT_HP,X
    JSR dbg_hex
    JSR dbg_newline
    LDX act_i
    RTS

; "KILL k X=xxxx SCORE=dddddd": actor act_i destroyed.
event_kill:
    LDA #SFX_EXPLODE
    JSR play_sfx
    LDA #<event_kill_text
    LDX #>event_kill_text
    JSR dbg_print
    JSR print_actor_letter
    LDA #<event_x_text
    LDX #>event_x_text
    JSR dbg_print
    LDX act_i
    LDA ACT_XH,X
    JSR dbg_hex
    LDA ACT_XL,X
    JSR dbg_hex
    JSR print_score
    JSR dbg_newline
    LDX act_i
    RTS

print_actor_letter:
    LDX act_i
    LDY ACT_TYPE,X
    LDA actor_letters,Y
    STA DEBUG_PORT
    RTS

; " SCORE=dddddd"
print_score:
    LDA #<event_score_text
    LDX #>event_score_text
    JSR dbg_print
    LDX #0
@digit:
    LDA score,X
    CLC
    ADC #'0'
    STA DEBUG_PORT
    INX
    CPX #6
    BNE @digit
    RTS

; "HURT E=ee X=xxxx Y=yy"
event_hurt:
    LDA #SFX_HURT
    JSR play_sfx
    LDA #<event_hurt_text
    LDX #>event_hurt_text
    JSR dbg_print
    JSR print_energy
    JSR print_position
    JMP dbg_newline

print_energy:
    LDA #<event_energy_text
    LDX #>event_energy_text
    JSR dbg_print
    LDA energy
    JMP dbg_hex

; "PICK B BOLTS=bb SCORE=dddddd" or "PICK E E=ee"
event_pick_bolt:
    LDA #SFX_BOLT
    JSR play_sfx
    LDA #<event_pick_bolt_text
    LDX #>event_pick_bolt_text
    JSR dbg_print
    LDA bolts
    JSR dbg_hex
    JSR print_score
    JMP dbg_newline

event_pick_energy:
    LDA #SFX_ENERGY
    JSR play_sfx
    LDA #<event_pick_energy_text
    LDX #>event_pick_energy_text
    JSR dbg_print
    JSR print_energy
    JMP dbg_newline

; "PICK M": the magnet boots.
event_pick_boots:
    LDA #SFX_1UP
    JSR play_sfx
    LDA #<event_pick_boots_text
    LDX #>event_pick_boots_text
    JMP dbg_print

; "1UP L=ll"
event_extra_life:
    LDA #SFX_1UP
    JSR play_sfx
    LDA #<event_1up_text
    LDX #>event_1up_text
    JSR dbg_print
    JSR print_lives
    JMP dbg_newline

print_lives:
    LDA #<event_lives_text
    LDX #>event_lives_text
    JSR dbg_print
    LDA lives
    JMP dbg_hex

; "CHECKPOINT X=xxxx Y=yy": the restart point moved.
event_checkpoint:
    LDA #SFX_CHECKPOINT
    JSR play_sfx
    LDA #<event_checkpoint_text
    LDX #>event_checkpoint_text
    JSR dbg_print
    LDA #<event_x_text
    LDX #>event_x_text
    JSR dbg_print
    LDA check_x_hi
    JSR dbg_hex
    LDA check_x_lo
    JSR dbg_hex
    LDA #<event_y_text
    LDX #>event_y_text
    JSR dbg_print
    LDA check_y
    JSR dbg_hex
    JMP dbg_newline

; "DEATH L=ll X=xxxx Y=yy" (lives left after this one)
event_death:
    LDA #SFX_DEATH
    JSR play_sfx
    LDA #<event_death_text
    LDX #>event_death_text
    JSR dbg_print
    JSR print_lives
    JSR print_position
    JMP dbg_newline

; "RESPAWN X=xxxx Y=yy E=ee"
event_respawn:
    LDA #<event_respawn_text
    LDX #>event_respawn_text
    JSR dbg_print
    JSR print_position
    JSR print_energy
    JMP dbg_newline

; "GAMEOVER SCORE=dddddd"
event_game_over:
    LDA #<event_game_over_text
    LDX #>event_game_over_text
    JSR dbg_print
    JSR print_score
    JMP dbg_newline

; Select: "STATUS E=ee L=ll BOLTS=bb SCORE=dddddd LAG=nn OVF=nn X=xxxx
; Y=yy", all read from RAM, for replay tests (OVF: play frames with more than
; 8 sprites on a line).
event_status:
    LDA #<event_status_text
    LDX #>event_status_text
    JSR dbg_print
    JSR print_energy
    JSR print_lives
    LDA #<event_bolts_text
    LDX #>event_bolts_text
    JSR dbg_print
    LDA bolts
    JSR dbg_hex
    JSR print_score
    LDA #<event_lag_text
    LDX #>event_lag_text
    JSR dbg_print
    LDA lag_frames
    JSR dbg_hex
    LDA #<event_ovf_text
    LDX #>event_ovf_text
    JSR dbg_print
    LDA ovf_frames
    JSR dbg_hex
    JSR print_position
    JMP dbg_newline

; "BOSS STUCK X=xxxx": The Drill drilled itself into a wall.
event_boss_stuck:
    LDA #SFX_RUMBLE
    JSR play_sfx
    LDA #<event_boss_stuck_text
    LDX #>event_boss_stuck_text
    JSR dbg_print
    LDA BOSS_XH
    JSR dbg_hex
    LDA BOSS_XL
    JSR dbg_hex
    JMP dbg_newline

; "BOSS HIT HP=hh"
event_boss_hit:
    LDA #SFX_HIT
    JSR play_sfx
    LDA #<event_boss_hit_text
    LDX #>event_boss_hit_text
    JSR dbg_print
    LDA BOSS_HEALTH
    JSR dbg_hex
    JMP dbg_newline

; "BOSS DOWN SCORE=dddddd" and "WIN SCORE=dddddd"
event_boss_down:
    LDA #SFX_BIG_BOOM
    JSR play_sfx
    LDA #<event_boss_down_text
    LDX #>event_boss_down_text
    JSR dbg_print
    JSR print_score
    JMP dbg_newline

event_win:
    LDA #<event_win_text
    LDX #>event_win_text
    JSR dbg_print
    JSR print_score
    JMP dbg_newline

; "LEVEL n" when a new level begins; "EXIT X=xxxx" at the level's exit.
event_level:
    LDA #<event_level_text
    LDX #>event_level_text
    JSR dbg_print
    LDA level
    CLC
    ADC #'1'
    STA DEBUG_PORT
    JMP dbg_newline

event_exit:
    LDA #<event_exit_text
    LDX #>event_exit_text
    JSR dbg_print
    LDA px_hi
    JSR dbg_hex
    LDA px_lo
    JSR dbg_hex
    JMP dbg_newline

; "MAGNET ON X= Y=" / "MAGNET OFF X= Y="
event_magnet:
    LDA #<event_magnet_on_text
    LDX #>event_magnet_on_text
    LDY magnet
    BNE @print
    LDA #<event_magnet_off_text
    LDX #>event_magnet_off_text
@print:
    JSR dbg_print
    JSR print_position
    JMP dbg_newline

; "CRUSH X=xxxx Y=yy": the collapse caught Bitt against a wall.
event_crush:
    LDA #<event_crush_text
    LDX #>event_crush_text
    JSR dbg_print
    JSR print_position
    JMP dbg_newline

; "PAUSE" / "RESUME"
event_pause:
    LDA #SFX_PAUSE
    JSR play_sfx
    LDA paused
    BEQ @resume
    JSR music_pause
    JMP @text
@resume:
    JSR music_resume
@text:

    LDA #<event_pause_text
    LDX #>event_pause_text
    LDY paused
    BNE @print
    LDA #<event_resume_text
    LDX #>event_resume_text
@print:
    JMP dbg_print

; " X=xxxx Y=yy" for the player.
print_position:
    LDA #<event_x_text
    LDX #>event_x_text
    JSR dbg_print
    LDA px_hi
    JSR dbg_hex
    LDA px_lo
    JSR dbg_hex
    LDA #<event_y_text
    LDX #>event_y_text
    JSR dbg_print
    LDA py_lo
    JMP dbg_hex

event_title:
    .byte "TITLE\n", 0
event_play:
    .byte "PLAY\n", 0
event_demo:
    .byte "DEMO\n", 0
event_jump_text:
    .byte "JUMP ", 0
event_land_text:
    .byte "LAND", 0
event_edge_text:
    .byte "EDGE", 0
event_pit_text:
    .byte "PIT", 0
event_end_text:
    .byte "END", 0
event_fire_text:
    .byte "FIRE ", 0
event_hit_text:
    .byte "HIT ", 0
event_kill_text:
    .byte "KILL ", 0
event_hurt_text:
    .byte "HURT", 0
event_pick_bolt_text:
    .byte "PICK B BOLTS=", 0
event_pick_energy_text:
    .byte "PICK E", 0
event_1up_text:
    .byte "1UP", 0
event_checkpoint_text:
    .byte "CHECKPOINT", 0
event_death_text:
    .byte "DEATH", 0
event_respawn_text:
    .byte "RESPAWN", 0
event_game_over_text:
    .byte "GAMEOVER", 0
event_boss_start_text:
    .byte "BOSS START\n", 0
event_boss_stuck_text:
    .byte "BOSS STUCK X=", 0
event_core_open_text:
    .byte "BOSS OPEN\n", 0
event_boss_hit_text:
    .byte "BOSS HIT HP=", 0
event_boss_down_text:
    .byte "BOSS DOWN", 0
event_win_text:
    .byte "WIN", 0
event_pick_boots_text:
    .byte "PICK M\n", 0
event_level_text:
    .byte "LEVEL ", 0
event_exit_text:
    .byte "EXIT X=", 0
event_magnet_on_text:
    .byte "MAGNET ON", 0
event_magnet_off_text:
    .byte "MAGNET OFF", 0
event_crush_text:
    .byte "CRUSH", 0
event_pause_text:
    .byte "PAUSE\n", 0
event_resume_text:
    .byte "RESUME\n", 0
event_status_text:
    .byte "STATUS", 0
event_bolts_text:
    .byte " BOLTS=", 0
event_ovf_text:
    .byte " OVF=", 0
event_lag_text:
    .byte " LAG=", 0
event_hp_text:
    .byte " HP=", 0
event_score_text:
    .byte " SCORE=", 0
event_energy_text:
    .byte " E=", 0
event_lives_text:
    .byte " L=", 0
shot_letters:
    .byte "-SC"
actor_letters:
    .byte "-CHFTRBELPMM"
event_x_text:
    .byte " X=", 0
event_y_text:
    .byte " Y=", 0
event_peak_text:
    .byte " PEAK=", 0
event_cam_text:
    .byte " CAM=", 0

; Recorded attract-demo input: (buttons, frames) pairs, 0 frames ends.
demo_script:
    .byte 0, 19
    .byte BTN_B, 2                ; Two sparks for the first Crawler.
    .byte 0, 13
    .byte BTN_B, 2
    .byte 0, 53
    .byte BTN_RIGHT, 180          ; Collect three bolts.
    .byte BTN_RIGHT | BTN_A, 20   ; Jump the first pit.
    .byte BTN_RIGHT, 20
    .byte 0, 20
    .byte BTN_B, 2
    .byte 0, 18
    .byte BTN_B, 20               ; Spark, then keep B held to charge.
    .byte BTN_RIGHT | BTN_B, 40
    .byte BTN_B, 20
    .byte 0, 60                   ; Release: charged shot at the Hopper.
    .byte BTN_RIGHT, 80
    .byte BTN_RIGHT | BTN_A, 30   ; Up the 32-pixel step, into a Crawler.
    .byte BTN_RIGHT, 95
    .byte BTN_B, 2
    .byte 0, 13
    .byte BTN_B, 2
    .byte 0, 18
    .byte BTN_RIGHT, 164
    .byte BTN_RIGHT | BTN_A, 30   ; Off the ledge, then jump in coyote time.
    .byte BTN_RIGHT, 14
    .byte BTN_RIGHT | BTN_A, 30   ; Pressed before landing: buffered jump.
    .byte BTN_RIGHT, 20
    .byte BTN_RIGHT | BTN_A, 4    ; Short tap: low jump, past the checkpoint.
    .byte BTN_RIGHT, 30
    .byte BTN_LEFT, 40            ; Turn around and scroll back a little.
    .byte 0, 30
    .byte 0, 0
