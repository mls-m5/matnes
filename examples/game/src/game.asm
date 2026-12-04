; Rostbit: game flow, energy, damage, death and restart, score.
; Copyright (c) Mattias Lasersköld. All rights reserved.

MAX_ENERGY = 8
START_LIVES = 3
MAX_LIVES = 9
INVULN_FRAMES = 90     ; Blinking invulnerability after a hit.
HURT_LOCK_FRAMES = 10  ; Knockback frames without run control.
KNOCK_SPEED = $0100
KNOCK_JUMP = $0280
DEATH_FRAMES = 90      ; Pause between a death and the restart.
BOLTS_PER_LIFE = 100
BATTERY_ENERGY = 4

SPAWN_ACTIVE = 1       ; An actor slot holds this spawn.
SPAWN_WAIT = 2         ; Killed or culled: waits until it leaves the window.
SPAWN_GONE = 4         ; Collected item: never again in this game.

start_game:
    LDA #1
    STA state
    JSR new_game
    LDA #0
    JSR begin_level
    LDA #<event_play
    LDX #>event_play
    LDY demo_mode
    BEQ @print
    LDA #<event_demo
    LDX #>event_demo
@print:
    JMP dbg_print

; From a level-clear screen: the next level, keeping score and lives.
next_level:
    LDA #1
    STA state
    LDA level
    CLC
    ADC #1
    JSR begin_level
    JMP event_level

new_game:
    LDA #START_LIVES
    STA lives
    LDA #0
    STA bolts
    STA boots
    LDX #5
@score:
    STA score,X
    DEX
    BPL @score
    RTS

; A = level: its map and spawns, Bitt at the start, the music.
begin_level:
    JSR load_level
    LDA #0
    STA check_x_hi
    LDX #0
@spawns:
    STA SPAWNF,X
    INX
    BPL @spawns
    LDA #START_X
    STA check_x_lo
    LDA #START_Y
    STA check_y
    JSR respawn
    LDA #SONG_MINE
    LDY lvl_mode      ; The collapse: the faster tune.
    BEQ @song
    LDA #SONG_BOSS
@song:
    JMP music_play

; Bitt reached the level's exit (lvl_exit): the last level is won.
check_exit:
    LDA lvl_exit+1
    ORA lvl_exit
    BEQ @done
    LDA dead_timer
    BNE @done
    LDA px_lo
    CMP lvl_exit
    LDA px_hi
    SBC lvl_exit+1
    BCC @done
    JSR event_exit
    JMP enter_level_end
@done:
    RTS

; Full energy at the last checkpoint; enemies and bullets return to their
; spawn points, collected items stay collected.
respawn:
    LDA #MAX_ENERGY
    STA energy
    LDA #0
    STA tick
    STA paused
    STA magnet
    STA BOSS_STATE
    STA invuln
    STA charge
    STA dead_timer
    STA hurt_lock
    LDX #NUM_SHOTS - 1
@shots:
    STA SHOT_KIND,X
    DEX
    BPL @shots
    LDX #NUM_ACTORS - 1
@actors:
    STA ACT_TYPE,X
    DEX
    BPL @actors
    LDX #NUM_BULLETS - 1
@bullets:
    STA BUL_ON,X
    DEX
    BPL @bullets
    LDX #0
@spawns:
    LDA SPAWNF,X
    AND #SPAWN_GONE
    STA SPAWNF,X
    INX
    BPL @spawns
    JSR reset_player
    JSR camera_follow
    JSR collapse_reset
    JMP redraw_level

game_update:
    LDA demo_done
    BEQ @run
    JSR event_end
    JMP enter_title
@run:
    LDA demo_mode
    BNE @live
    LDA pressed       ; Start pauses and resumes.
    AND #BTN_START
    BEQ @pause_state
    LDA paused
    EOR #1
    STA paused
    JSR event_pause
@pause_state:
    LDA paused
    BEQ @live
    JMP draw_all
@live:
    JSR time_attack_tick
    INC tick
    LDA dead_timer
    BEQ @alive
    DEC dead_timer
    BNE @objects
    JMP after_death
@alive:
    LDA invuln
    BEQ @move
    DEC invuln
@move:
    LDA pressed
    AND #BTN_SELECT
    BEQ @no_status
    JSR event_status
@no_status:
    JSR player_update
    JSR check_exit
    LDA state
    CMP #1
    BNE @left_play    ; The level is over.
    JSR update_camera
    JSR collapse_update
    LDA state
    CMP #1
    BNE @left_play
    JSR gun_update
@objects:
    JSR shots_update
    JSR spawn_update
    JSR actors_update
    JSR boss_update
    LDA state
    CMP #1
    BNE @left_play    ; Won: the victory screen has taken over.
    JSR bullets_update
    JMP draw_all
@left_play:
    RTS

after_death:
    LDA lives
    BNE @again
    JSR event_game_over
    JMP enter_game_over
@again:
    JSR respawn
    JMP event_respawn

; A = energy steps lost. Ignored while invulnerable or dying.
hurt_player:
    STA tmp4
    LDA invuln
    ORA dead_timer
    BNE @done
    SEC
    LDA energy
    SBC tmp4
    BCS @store
    LDA #0
@store:
    STA energy
    JSR event_hurt
    LDA energy
    BEQ player_die
    LDA #INVULN_FRAMES
    STA invuln
    LDA #HURT_LOCK_FRAMES
    STA hurt_lock
    LDA #0
    STA charge
    STA on_ground
    STA coyote
    LDA #<(65536 - KNOCK_JUMP)
    STA vy_lo
    LDA #>(65536 - KNOCK_JUMP)
    STA vy_hi
    LDA magnet        ; Knocked off a magnet plate: just fall.
    BEQ @push
    LDA #0
    STA magnet
    STA vy_lo
    STA vy_hi
    JSR event_magnet
@push:
    LDA facing        ; Pushed backwards, away from where Bitt looks.
    BNE @push_right
    LDA #<(65536 - KNOCK_SPEED)
    STA vx_lo
    LDA #>(65536 - KNOCK_SPEED)
    STA vx_hi
@done:
    RTS
@push_right:
    LDA #<KNOCK_SPEED
    STA vx_lo
    LDA #>KNOCK_SPEED
    STA vx_hi
    RTS

; Lose a life; an explosion replaces Bitt and the restart follows later.
player_die:
    LDA dead_timer
    BNE @done
    LDA #0
    STA energy
    STA charge
    STA invuln
    LDA time_attack   ; Time attack: deaths cost time, not lives.
    BNE @no_life
    DEC lives
@no_life:
    LDA #DEATH_FRAMES
    STA dead_timer
    JSR event_death
    LDA py_hi
    BNE @done         ; Fell out of the level: nothing to show.
    LDX #NUM_ACTORS - 1
@find:
    LDA ACT_TYPE,X
    BEQ @found
    DEX
    BPL @find
    RTS
@found:
    LDA px_lo
    STA ACT_XL,X
    LDA px_hi
    STA ACT_XH,X
    LDA py_lo
    CLC
    ADC #6
    STA ACT_Y,X
    JMP make_puff
@done:
    RTS

; X = digit (0 = hundred thousands .. 5 = ones), A = amount 0..9 to add.
add_score:
    CLC
    ADC score,X
@carry:
    CMP #10
    BCC @store
    SBC #10           ; Carry is set: no borrow, and +1 for the next digit.
    STA score,X
    DEX
    BMI @full
    LDA score,X
    ADC #0
    JMP @carry
@store:
    STA score,X
    RTS
@full:
    LDA #9
    LDX #5
@nines:
    STA score,X
    DEX
    BPL @nines
    RTS

pick_bolt:
    JSR collect_actor
    LDX #4
    LDA #5            ; 50 points.
    JSR add_score
    INC bolts
    LDA bolts
    CMP #BOLTS_PER_LIFE
    BNE @event
    LDA #0
    STA bolts
    LDA lives
    CMP #MAX_LIVES
    BCS @event
    INC lives
    JSR event_extra_life
@event:
    JMP event_pick_bolt

pick_battery:
    JSR collect_actor
    CLC
    LDA energy
    ADC #BATTERY_ENERGY
    CMP #MAX_ENERGY
    BCC @store
    LDA #MAX_ENERGY
@store:
    STA energy
    JMP event_pick_energy

pick_boots:
    JSR collect_actor
    LDA #1
    STA boots
    JMP event_pick_boots

; Removes item act_i for the rest of the game.
collect_actor:
    LDX act_i
    LDA #0
    STA ACT_TYPE,X
    LDY ACT_SPAWN,X
    LDA #SPAWN_GONE
    STA SPAWNF,Y
    RTS
