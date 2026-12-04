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

# Attract demo: ground, coyote and buffered jumps, full versus short jump
# height, scrolling right and back. Physics is per frame, so PAL matches NTSC.
set(expected_demo "DEMO
LAND X=0020 Y=A8 PEAK=A8
JUMP G X=0122 Y=A8
LAND X=015E Y=A8 PEAK=78
JUMP G X=021A Y=A8
LAND X=0248 Y=88 PEAK=78
EDGE X=037D Y=88
JUMP C X=0380 Y=88
LAND X=03C8 Y=A8 PEAK=59
JUMP B X=03C8 Y=A8
LAND X=0404 Y=A8 PEAK=78
JUMP G X=040D Y=A8
LAND X=0434 Y=A8 PEAK=8F
END X=042B Y=A8 CAM=03BB
TITLE
")
foreach(region IN ITEMS ntsc pal)
    run_frames(demo-${region} 1100 events --region ${region})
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

# Controller: Start, run right, jump. Bitt's lamp and the ceiling are drawn.
run_frames(play 200 events --hold 10-11:start --hold 20-140:right --hold 60-90:a)
if(NOT events MATCHES "PLAY\nLAND X=0020 Y=A8 PEAK=A8\nJUMP G X=0050 Y=A8\nLAND X=008C Y=A8 PEAK=78\n")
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
