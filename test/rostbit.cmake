# Rostbit (examples/game) headless checks. Copyright (c) Mattias Lasersköld.
# All rights reserved. Uses the attract demo (recorded input inside the ROM),
# controller input via --hold, debug-port events and selected PPM pixels.
file(MAKE_DIRECTORY "${WORK}")

function(pixel ppm x y out)
    math(EXPR offset "15 + (${y} * 256 + ${x}) * 3")
    file(READ "${ppm}" rgb OFFSET ${offset} LIMIT 3 HEX)
    set(${out} "${rgb}" PARENT_SCOPE)
endfunction()

function(run_frames name frames out_events)
    set(count --frames ${frames})
    if(frames EQUAL 0)
        set(count) # Length comes from --play.
    endif()
    execute_process(COMMAND "${CHECK}" frames --rom "${ROM}" ${count} --ppm "${WORK}/${name}.ppm"
        --debug-port ${ARGN}
        RESULT_VARIABLE status OUTPUT_VARIABLE stdout ERROR_VARIABLE stderr TIMEOUT 120)
    if(NOT status EQUAL 0)
        message(FATAL_ERROR "${name}: matnes-check failed ${status}: ${stdout}${stderr}")
    endif()
    set(${out_events} "${stderr}" PARENT_SCOPE)
endfunction()

# Attract demo: two sparks per Crawler, bolts, a charged shot through the
# Hopper, damage on the step, coyote and buffered jumps, the checkpoint, and
# full versus short jump height. Physics is per frame, so PAL matches NTSC.
set(expected_demo "DEMO
LAND X=0020 Y=A8 PEAK=A8
FIRE S X=0024 Y=B2
FIRE S X=0024 Y=B2
HIT C HP=01
KILL C X=00D9 SCORE=000100
PICK B BOLTS=01 SCORE=000150
PICK B BOLTS=02 SCORE=000200
PICK B BOLTS=03 SCORE=000250
JUMP G X=0122 Y=A8
LAND X=015E Y=A8 PEAK=78
FIRE S X=016B Y=B2
FIRE S X=016B Y=B2
HIT C HP=01
KILL C X=01CC SCORE=000350
FIRE C X=01A4 Y=B2
KILL H X=0220 SCORE=000550
JUMP G X=020C Y=A8
LAND X=023B Y=88 PEAK=78
HURT E=07 X=029F Y=88
LAND X=0292 Y=88 PEAK=81
FIRE S X=0297 Y=92
HIT C HP=01
FIRE S X=0298 Y=92
KILL C X=0295 SCORE=000650
PICK B BOLTS=04 SCORE=000700
EDGE X=037D Y=88
JUMP C X=037E Y=88
LAND X=03C6 Y=A8 PEAK=58
JUMP B X=03C6 Y=A8
PICK B BOLTS=05 SCORE=000750
LAND X=0402 Y=A8 PEAK=78
JUMP G X=040B Y=A8
CHECKPOINT X=0410 Y=A8
LAND X=0432 Y=A8 PEAK=8F
END X=0429 Y=A8 CAM=03B9
TITLE
")
foreach(region IN ITEMS ntsc pal)
    run_frames(demo-${region} 1350 events --region ${region})
    string(FIND "${events}" "${expected_demo}" found)
    if(found EQUAL -1)
        message(FATAL_ERROR "Attract demo (${region}) differs. Expected:\n${expected_demo}\nGot:\n${events}")
    endif()
endforeach()

# Title screen: text pixels lit, background black.
run_frames(title 60 events)
pixel("${WORK}/title.ppm" 97 64 lit)   # Top-left of the R in ROSTBIT.
pixel("${WORK}/title.ppm" 0 0 dark)
if(NOT events MATCHES "TITLE\n" OR lit STREQUAL "000000" OR lit STREQUAL dark)
    message(FATAL_ERROR "Title screen wrong: lit=${lit} dark=${dark} events=${events}")
endif()

# Controller: Start, run right, jump (a bolt in the air), two more bolts, then
# the first Crawler hurts and knocks Bitt back. Bitt's lamp and the ceiling are
# drawn.
run_frames(play 200 events --hold 10-11:start --hold 20-140:right --hold 60-90:a)
if(NOT events MATCHES "PLAY\nLAND X=0020 Y=A8 PEAK=A8\nJUMP G X=0050 Y=A8\nPICK B BOLTS=01 SCORE=000050\nLAND X=008C Y=A8 PEAK=78\nPICK B BOLTS=02 SCORE=000100\nPICK B BOLTS=03 SCORE=000150\nHURT E=07 X=00BB Y=A8\nLAND X=00AE Y=A8 PEAK=A1\n")
    message(FATAL_ERROR "Controller play differs: ${events}")
endif()
run_frames(start 30 events --hold 10-11:start)
pixel("${WORK}/start.ppm" 38 168 lamp)  # Lamp pixel of Bitt at x=32, y=168.
pixel("${WORK}/start.ppm" 8 8 rock)     # Ceiling rock.
pixel("${WORK}/start.ppm" 128 100 air)  # Dark mine air.
if(lamp STREQUAL "000000" OR rock STREQUAL "000000" OR NOT air STREQUAL "000000")
    message(FATAL_ERROR "Play screen pixels wrong: lamp=${lamp} rock=${rock} air=${air}")
endif()

# ST1: savestate determinism through the CLI.
execute_process(COMMAND "${CHECK}" state-verify --rom "${ROM}" --frames 200 --more 100
    RESULT_VARIABLE status OUTPUT_VARIABLE stdout ERROR_VARIABLE stderr TIMEOUT 120)
if(NOT status EQUAL 0 OR NOT stdout MATCHES "state-verify frames=200 more=100 bytes=[0-9]+ hash=([0-9A-F]+) replay=([0-9A-F]+) OK")
    message(FATAL_ERROR "state-verify failed: ${status} ${stdout}${stderr}")
endif()

# ST2: record a controller session, play it back (same events and picture),
# then record from picture 120 with an embedded savestate and replay that.
run_frames(record 300 recorded --hold 10-11:start --hold 20-250:right --hold 60-90:a --hold 150-160:a
    --record "${WORK}/session.mnr")
file(READ "${WORK}/session.mnr" session)
if(NOT session MATCHES "^MATNES-RECORDING 1\nrom-crc [0-9A-F]+\nregion ntsc\nemulator [^\n]+\nstart cold\nframes 300\n.*\n9 08 00\n11 00 00\n19 80 00\n59 81 00\n")
    message(FATAL_ERROR "Unexpected recording:\n${session}")
endif()
run_frames(replay 0 replayed --play "${WORK}/session.mnr")
string(REGEX REPLACE "frames=[^\n]*\n" "" recorded_events "${recorded}")
string(REGEX REPLACE "frames=[^\n]*\n" "" replayed_events "${replayed}")
file(SHA256 "${WORK}/record.ppm" recorded_picture)
file(SHA256 "${WORK}/replay.ppm" replayed_picture)
if(NOT recorded_events STREQUAL replayed_events OR NOT recorded_picture STREQUAL replayed_picture)
    message(FATAL_ERROR "Playback differs:\n${recorded_events}\n--\n${replayed_events}")
endif()
run_frames(partial 300 ignored --play "${WORK}/session.mnr" --record "${WORK}/partial.mnr" --record-start 120)
file(READ "${WORK}/partial.mnr" partial)
if(NOT partial MATCHES "\nstart state [A-Za-z0-9+/=]+\nframes 180\n")
    message(FATAL_ERROR "Recording from a savestate lacks its state: ${partial}")
endif()
run_frames(from_state 0 ignored --play "${WORK}/partial.mnr")
file(SHA256 "${WORK}/from_state.ppm" state_picture)
if(NOT state_picture STREQUAL recorded_picture)
    message(FATAL_ERROR "Playback from an embedded savestate ends on a different picture")
endif()

# SPEL2: a recorded session (rostbit-spel2.mnr) with sparks, a charged shot,
# bolts, a battery, damage, a checkpoint, a death and the restart, in NTSC and
# PAL. Crawlers die from 2 sparks, Hoppers from 3 sparks or 1 charged shot.
# STATUS lines (Select) print energy, lives, bolts, score and lag frames
# straight from RAM; LAG=04 per redraw means no slow frames during play.
execute_process(COMMAND "${CHECK}" frames --rom "${ROM}" --frames 1 --ppm "${WORK}/crc.ppm"
    RESULT_VARIABLE status OUTPUT_VARIABLE stdout ERROR_VARIABLE stderr TIMEOUT 60)
if(NOT "${stdout}${stderr}" MATCHES "crc32=([0-9A-F]+)")
    message(FATAL_ERROR "No ROM CRC: ${stdout}${stderr}")
endif()
set(rom_crc "${CMAKE_MATCH_1}")
file(READ "${CMAKE_CURRENT_LIST_DIR}/rostbit-spel2.mnr" spel2)
string(REPLACE "rom-crc 00000000" "rom-crc ${rom_crc}" spel2 "${spel2}")
set(expected_spel2 "PLAY
LAND X=0020 Y=A8 PEAK=A8
FIRE S X=0024 Y=B2
FIRE S X=0024 Y=B2
HIT C HP=01
KILL C X=00DB SCORE=000100
STATUS E=08 L=03 BOLTS=00 SCORE=000100 LAG=04 OVF=00 X=0020 Y=A8
PICK B BOLTS=01 SCORE=000150
PICK B BOLTS=02 SCORE=000200
PICK B BOLTS=03 SCORE=000250
JUMP G X=0122 Y=A8
LAND X=015E Y=A8 PEAK=78
FIRE S X=016B Y=B2
FIRE S X=016B Y=B2
HIT C HP=01
KILL C X=01CC SCORE=000350
FIRE C X=01A4 Y=B2
KILL H X=0220 SCORE=000550
STATUS E=08 L=03 BOLTS=03 SCORE=000550 LAG=04 OVF=00 X=01A0 Y=A8
JUMP G X=020C Y=A8
LAND X=023B Y=88 PEAK=78
HURT E=07 X=029F Y=88
LAND X=0292 Y=88 PEAK=81
FIRE S X=0297 Y=92
HIT C HP=01
FIRE S X=0298 Y=92
KILL C X=0295 SCORE=000650
PICK B BOLTS=04 SCORE=000700
EDGE X=037D Y=88
LAND X=0395 Y=A8 PEAK=88
PICK E E=08
JUMP G X=03C3 Y=A8
STATUS E=08 L=03 BOLTS=04 SCORE=000700 LAG=04 OVF=00 X=03D2 Y=83
PICK B BOLTS=05 SCORE=000750
LAND X=03FF Y=A8 PEAK=78
CHECKPOINT X=0410 Y=A8
JUMP G X=043B Y=A8
LAND X=0469 Y=88 PEAK=78
EDGE X=046E Y=88
FIRE S X=047F Y=9D
LAND X=047F Y=A8 PEAK=88
HIT H HP=02
FIRE S X=0483 Y=B2
HIT H HP=01
FIRE S X=0483 Y=B2
KILL H X=0493 SCORE=000950
FIRE S X=0483 Y=B2
STATUS E=08 L=03 BOLTS=05 SCORE=000950 LAG=04 OVF=00 X=0484 Y=A8
HURT E=07 X=054F Y=A8
LAND X=0541 Y=A8 PEAK=A1
EDGE X=05AD Y=A8
PIT X=05BA Y=EA
DEATH L=02 X=05BA Y=EA
RESPAWN X=0410 Y=A8 E=08
LAND X=0410 Y=A8 PEAK=A8
STATUS E=08 L=02 BOLTS=05 SCORE=000950 LAG=08 OVF=00 X=0410 Y=A8
")
foreach(region IN ITEMS ntsc pal)
    string(REPLACE "region ntsc" "region ${region}" session "${spel2}")
    file(WRITE "${WORK}/spel2-${region}.mnr" "${session}")
    run_frames(spel2-${region} 0 events --play "${WORK}/spel2-${region}.mnr" --region ${region})
    string(FIND "${events}" "${expected_spel2}" found)
    if(found EQUAL -1)
        message(FATAL_ERROR "SPEL2 replay (${region}) differs. Expected:\n${expected_spel2}\nGot:\n${events}")
    endif()
endforeach()
# The restart picture: HUD (energy pips, lives, score) and the lit lamp.
pixel("${WORK}/spel2-ntsc.ppm" 17 21 pip)     # First energy pip.
pixel("${WORK}/spel2-ntsc.ppm" 16 21 air)     # Beside it: dark mine air.
if(pip STREQUAL "000000" OR NOT air STREQUAL "000000")
    message(FATAL_ERROR "SPEL2 HUD pixels wrong: pip=${pip} air=${air}")
endif()


# Password screen: Select on the title, a wrong word, then GLOW, which starts
# level 3 with the magnet boots (rostbit-password.mnr).
file(READ "${CMAKE_CURRENT_LIST_DIR}/rostbit-password.mnr" password)
string(REPLACE "rom-crc 00000000" "rom-crc ${rom_crc}" password "${password}")
file(WRITE "${WORK}/password.mnr" "${password}")
run_frames(password 0 events --play "${WORK}/password.mnr")
if(NOT events MATCHES "TITLE\nPASSWORD\nPASSWORD WRONG\nPASSWORD OK\nLEVEL 3\nLAND X=0020 Y=A8 PEAK=A8\n")
    message(FATAL_ERROR "Password screen differs: ${events}")
endif()

# Time attack (rostbit-timeattack.mnr): level 3 twice from the title menu. The
# first run sets the session's best time, the second, one second slower,
# keeps it. The same 2624 frames read 0:43:44 at 60 and 0:52:24 at 50 per s.
file(READ "${CMAKE_CURRENT_LIST_DIR}/rostbit-timeattack.mnr" timeattack)
string(REPLACE "rom-crc 00000000" "rom-crc ${rom_crc}" timeattack "${timeattack}")
foreach(case IN ITEMS "ntsc;0:43:44;0:45:14" "pal;0:52:24;0:54:14")
    list(GET case 0 region)
    list(GET case 1 first)
    list(GET case 2 second)
    string(REPLACE "region ntsc" "region ${region}" session "${timeattack}")
    file(WRITE "${WORK}/timeattack-${region}.mnr" "${session}")
    run_frames(timeattack-${region} 0 events --play "${WORK}/timeattack-${region}.mnr" --region ${region})
    if(NOT events MATCHES "TIME ATTACK 3\n.*TIME ${first} BEST ${first} NEW\nTITLE\nTIME ATTACK 3\n.*TIME ${second} BEST ${first}\n"
       OR events MATCHES "DEATH")
        message(FATAL_ERROR "Time attack (${region}) differs: ${events}")
    endif()
endforeach()
