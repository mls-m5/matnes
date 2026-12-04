# Runs the native SDL frontend headless (SDL offscreen driver) through its real
# loop: A1 smoke and the TROM controller program, in 60 Hz and PAL mode.
set(ENV{SDL_VIDEODRIVER} offscreen)
set(ENV{SDL_AUDIODRIVER} dummy)
set(ENV{MATNES_CONFIG_DIR} "${WORK}/native-config") # Never the user's ~/.config.
file(REMOVE_RECURSE "${WORK}/native-config")
execute_process(COMMAND "${MATNES}" "${SMOKE}" --exit-after 5
    RESULT_VARIABLE status OUTPUT_VARIABLE out ERROR_VARIABLE err TIMEOUT 20)
if(NOT status EQUAL 0 OR NOT out MATCHES "pictures=5 \\$0010=42")
    message(FATAL_ERROR "native A1 smoke failed: ${status}: ${out}${err}")
endif()
execute_process(COMMAND "${ASM}" "${CONTROLLER}" -o "${WORK}/native-controller.nes"
    RESULT_VARIABLE status OUTPUT_QUIET ERROR_VARIABLE err TIMEOUT 10)
if(NOT status EQUAL 0)
    message(FATAL_ERROR "assembling controller failed: ${err}")
endif()
foreach(region IN ITEMS 60hz pal)
    execute_process(COMMAND "${MATNES}" "${WORK}/native-controller.nes" --region ${region} --exit-after 30
        RESULT_VARIABLE status OUTPUT_VARIABLE out ERROR_VARIABLE err TIMEOUT 20)
    # No input: pads read 0, sprite X stays 120 ($78), self-check passed ($6000=00).
    if(NOT status EQUAL 0 OR NOT out MATCHES "pictures=30 \\$0010=00 00 [0-9A-F][0-9A-F] 78 \\$6000=00")
        message(FATAL_ERROR "native controller (${region}) failed: ${status}: ${out}${err}")
    endif()
endforeach()
execute_process(COMMAND "${MATNES}" "${WORK}/missing.nes" RESULT_VARIABLE status OUTPUT_QUIET ERROR_QUIET TIMEOUT 10)
if(status EQUAL 0)
    message(FATAL_ERROR "a missing ROM must fail")
endif()
# ST3: a recording made by matnes-check plays back through the native frontend.
if(CHECK)
    execute_process(COMMAND "${CHECK}" frames --rom "${WORK}/native-controller.nes" --frames 40 --ppm "${WORK}/native-rec.ppm"
        --hold 5-30:b --record "${WORK}/native.mnr"
        RESULT_VARIABLE status OUTPUT_QUIET ERROR_VARIABLE err TIMEOUT 20)
    if(NOT status EQUAL 0)
        message(FATAL_ERROR "recording failed: ${err}")
    endif()
    execute_process(COMMAND "${MATNES}" "${WORK}/native-controller.nes" --region profile --play "${WORK}/native.mnr"
        --exit-after 40 RESULT_VARIABLE status OUTPUT_VARIABLE out ERROR_VARIABLE err TIMEOUT 20)
    # 26 pictures with B: sprite X 120 + 26 = 146 ($92).
    if(NOT status EQUAL 0 OR NOT out MATCHES "pictures=40 \\$0010=00 00 [0-9A-F][0-9A-F] 92 ")
        message(FATAL_ERROR "native playback failed: ${status}: ${out}${err}")
    endif()
endif()
# F: the region choice is remembered per game (PRG+CHR CRC).
execute_process(COMMAND "${MATNES}" "${WORK}/native-controller.nes" --region pal --exit-after 2
    RESULT_VARIABLE status OUTPUT_QUIET ERROR_VARIABLE err TIMEOUT 20)
execute_process(COMMAND "${MATNES}" "${WORK}/native-controller.nes" --exit-after 2
    RESULT_VARIABLE status OUTPUT_QUIET ERROR_VARIABLE err TIMEOUT 20)
if(NOT status EQUAL 0 OR NOT err MATCHES "mode pal \\(saved for this game\\)" OR NOT err MATCHES "machine=pal")
    message(FATAL_ERROR "saved region choice not used: ${err}")
endif()
if(NOT err MATCHES "presentations [0-9]+ new [0-9]+ repeated [0-9]+ skipped 0")
    message(FATAL_ERROR "presentation report missing: ${err}")
endif()
# PI4: the console ROM list finds ROMs in a folder and draws itself.
file(MAKE_DIRECTORY "${WORK}/console-roms/stick")
file(COPY "${WORK}/native-controller.nes" DESTINATION "${WORK}/console-roms/stick")
execute_process(COMMAND "${MATNES}" --console "${WORK}/console-roms" --launcher-snapshot "${WORK}/launcher.ppm"
    RESULT_VARIABLE status ERROR_VARIABLE err TIMEOUT 20)
file(SIZE "${WORK}/launcher.ppm" size)
if(NOT status EQUAL 0 OR NOT size EQUAL 184335)
    message(FATAL_ERROR "console ROM list failed: ${status} ${size}: ${err}")
endif()
