# Rostbit (examples/game) level 1 replay test. Copyright (c) Mattias
# Lasersköld. All rights reserved.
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
        RESULT_VARIABLE status OUTPUT_VARIABLE stdout ERROR_VARIABLE stderr TIMEOUT 300)
    if(NOT status EQUAL 0)
        message(FATAL_ERROR "${name}: matnes-check failed ${status}: ${stdout}${stderr}")
    endif()
    set(${out_events} "${stderr}" PARENT_SCOPE)
endfunction()

execute_process(COMMAND "${CHECK}" frames --rom "${ROM}" --frames 1 --ppm "${WORK}/crc.ppm"
    RESULT_VARIABLE status OUTPUT_VARIABLE stdout ERROR_VARIABLE stderr TIMEOUT 60)
if(NOT "${stdout}${stderr}" MATCHES "crc32=([0-9A-F]+)")
    message(FATAL_ERROR "No ROM CRC: ${stdout}${stderr}")
endif()
set(rom_crc "${CMAKE_MATCH_1}")
# SPEL3: level 1 from the title to the won boss fight (rostbit-level1.mnr),
# compared line by line with rostbit-level1.events in NTSC and PAL: moving
# platforms, turrets, three checkpoints, The Drill (BOSS START/STUCK/HIT/DOWN),
# WIN and the way back to the title. STATUS lines check RAM and LAG=04 shows
# that no frame ran late, also during the boss fight.
file(READ "${CMAKE_CURRENT_LIST_DIR}/rostbit-level1.mnr" level1)
string(REPLACE "rom-crc 00000000" "rom-crc ${rom_crc}" level1 "${level1}")
file(STRINGS "${CMAKE_CURRENT_LIST_DIR}/rostbit-level1.events" expected_lines REGEX "^[^#]" ENCODING UTF-8)
string(REPLACE ";" "\n" expected_level1 "${expected_lines}")
foreach(region IN ITEMS ntsc pal)
    string(REPLACE "region ntsc" "region ${region}" session "${level1}")
    file(WRITE "${WORK}/level1-${region}.mnr" "${session}")
    run_frames(level1-${region} 0 events --play "${WORK}/level1-${region}.mnr" --region ${region})
    string(REGEX REPLACE "^Loaded[^\n]*\n" "" events "${events}")
    string(REGEX REPLACE "Machine region override[^\n]*\n" "" events "${events}")
    string(REGEX REPLACE "frames=[^\n]*\n$" "" events "${events}")
    if(NOT events STREQUAL "${expected_level1}\n")
        file(WRITE "${WORK}/level1-${region}.events" "${events}")
        message(FATAL_ERROR "Level 1 replay (${region}) differs from rostbit-level1.events; "
            "got ${WORK}/level1-${region}.events")
    endif()
endforeach()
# The victory screen: text on black, before Start leads back to the title.
run_frames(victory 3799 ignored --play "${WORK}/level1-ntsc.mnr")
pixel("${WORK}/victory.ppm" 41 80 text)   # The Y of "YOU STOPPED THE DRILL!".
pixel("${WORK}/victory.ppm" 8 200 black)
if(text STREQUAL "000000" OR NOT black STREQUAL "000000")
    message(FATAL_ERROR "Victory screen pixels wrong: text=${text} black=${black}")
endif()
