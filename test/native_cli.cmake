# Runs the native SDL frontend headless (SDL offscreen driver) through its real
# loop: A1 smoke and the TROM controller program, in 60 Hz and PAL mode.
set(ENV{SDL_VIDEODRIVER} offscreen)
set(ENV{SDL_AUDIODRIVER} dummy)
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
