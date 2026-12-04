# Rostbit (examples/game) whole-game replay test. Copyright (c) Mattias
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
# The whole game from the title (rostbit-game.mnr), compared line by line with
# rostbit-game.events in NTSC and PAL. Level 1: combat, turrets, three
# checkpoints, a wait of eight platform cycles at the wide pit (the moving
# platforms stay in view and in step) and the crossing, The Drill (BOSS
# START/STUCK/HIT/DOWN, WIN). Level 2: the magnet boots (PICK M, MAGNET ON/OFF),
# ceiling walks over pits and a wall, a coyote jump onto a plate, EXIT at the
# Core's gate. Level 3: the Core fought from the ceiling plate (BOSS OPEN).
# Level 4: the collapse, scrolling by itself, up to the lift (EXIT); the won
# game, the credits and the way back to the title. STATUS lines check RAM; LAG only
# grows by the level redraws, so no frame of play runs late.
file(READ "${CMAKE_CURRENT_LIST_DIR}/rostbit-game.mnr" game)
string(REPLACE "rom-crc 00000000" "rom-crc ${rom_crc}" game "${game}")
file(STRINGS "${CMAKE_CURRENT_LIST_DIR}/rostbit-game.events" expected_lines REGEX "^[^#]" ENCODING UTF-8)
string(REPLACE ";" "\n" expected_game "${expected_lines}")
foreach(region IN ITEMS ntsc pal)
    string(REPLACE "region ntsc" "region ${region}" session "${game}")
    file(WRITE "${WORK}/game-${region}.mnr" "${session}")
    run_frames(game-${region} 0 events --play "${WORK}/game-${region}.mnr" --region ${region})
    string(REGEX REPLACE "^Loaded[^\n]*\n" "" events "${events}")
    string(REGEX REPLACE "Machine region override[^\n]*\n" "" events "${events}")
    string(REGEX REPLACE "frames=[^\n]*\n$" "" events "${events}")
    if(NOT events STREQUAL "${expected_game}\n")
        file(WRITE "${WORK}/game-${region}.events" "${events}")
        message(FATAL_ERROR "Game replay (${region}) differs from rostbit-game.events; "
            "got ${WORK}/game-${region}.events")
    endif()
endforeach()
# The end screens: LEVEL 1, 2 and 3 CLEAR, the won game and the credits.
foreach(screen IN ITEMS "clear1;4199;41" "clear2;6209;41" "clear3;9159;25" "won;12215;41" "credits;12335;97")
    list(GET screen 0 name)
    list(GET screen 1 frame)
    list(GET screen 2 x)
    run_frames(${name} ${frame} ignored --play "${WORK}/game-ntsc.mnr")
    set(y 80)                                   # The Y of "YOU ..." ...
    if(name STREQUAL "credits")
        set(y 48)                               # ... or the R of ROSTBIT.
    endif()
    pixel("${WORK}/${name}.ppm" ${x} ${y} text)
    pixel("${WORK}/${name}.ppm" 8 200 black)
    if(text STREQUAL "000000" OR NOT black STREQUAL "000000")
        message(FATAL_ERROR "End screen ${name} pixels wrong: text=${text} black=${black}")
    endif()
endforeach()
