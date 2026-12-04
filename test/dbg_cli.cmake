# DBG1 end to end: matnes-asm --symbols and matnes-check run on the CC0
# examples/tests/debug.asm program.
file(MAKE_DIRECTORY "${WORK}")
set(rom "${WORK}/debug.nes")
set(sym "${WORK}/debug.sym")
execute_process(COMMAND "${ASM}" "${SOURCE}" -o "${rom}" --symbols "${sym}"
    RESULT_VARIABLE status OUTPUT_VARIABLE stdout ERROR_VARIABLE stderr TIMEOUT 10)
if(NOT status EQUAL 0)
    message(FATAL_ERROR "Assembling debug.asm failed: ${stdout}${stderr}")
endif()
file(READ "${sym}" symbols)
if(NOT symbols MATCHES "C016 STORE\n" OR NOT symbols MATCHES "401B DEBUG_PORT\n")
    message(FATAL_ERROR "Unexpected symbol file: ${symbols}")
endif()

function(run_check expected_status out_regex err_regex)
    execute_process(COMMAND "${CHECK}" run --rom "${rom}" ${ARGN}
        RESULT_VARIABLE status OUTPUT_VARIABLE stdout ERROR_VARIABLE stderr TIMEOUT 30)
    if(NOT status EQUAL expected_status OR NOT stdout MATCHES "${out_regex}" OR NOT stderr MATCHES "${err_regex}")
        message(FATAL_ERROR "run ${ARGN}: status ${status}\nstdout: ${stdout}\nstderr: ${stderr}")
    endif()
endfunction()

run_check(0 "STOP: 1 frames" "HEJ \\$2A\n" --frames 1 --debug-port)
run_check(0 "STOP: 1 frames" "^Loaded[^\n]*\n$" --frames 1) # Port is off by default.
run_check(0 "STOP: break at \\$C016 \\(STORE\\) cycle=[0-9]+\nCPU: PC:\\$C016 \\(STORE\\) A:2A" ""
    --frames 2 --symbols "${sym}" --break store)
run_check(0 "STOP: watch write \\$0010 = \\$2A by PC \\$C016 \\(STORE\\)" ""
    --frames 2 --symbols "${sym}" --watch $0010:w --dump-ram)
run_check(0 "RAM \\$0000-\\$07FF:\n0000: 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00\n0010: 2A" ""
    --frames 1 --dump-ram)
run_check(0 "PPU registers[^\n]*\nPalette RAM:\n3F00:.*OAM:\n0000:.*CIRAM" "" --frames 1 --dump-ppu)
run_check(0 "STOP: break at \\$C000 \\(RESET\\)" "" --frames 1 --symbols "${sym}" --break C000)

foreach(args IN ITEMS "--frames;1;--break;store" "--frames;1;--symbols;${sym};--watch;$10:x"
        "--frames;1;--symbols;${WORK}/missing.sym" "--break;store" "--frames;1;--max-cycles;10")
    execute_process(COMMAND "${CHECK}" run --rom "${rom}" ${args}
        RESULT_VARIABLE status OUTPUT_QUIET ERROR_QUIET TIMEOUT 10)
    if(NOT status EQUAL 1)
        message(FATAL_ERROR "Expected run failure for ${args}, got ${status}")
    endif()
endforeach()
execute_process(COMMAND "${CHECK}" trace --rom "${rom}" --max-cycles 5 --dump-ram
    RESULT_VARIABLE status OUTPUT_QUIET ERROR_QUIET TIMEOUT 10)
if(NOT status EQUAL 1)
    message(FATAL_ERROR "trace must reject run-only options")
endif()
execute_process(COMMAND "${CHECK}" blargg --rom "${rom}" --max-cycles 1000 --debug-port
    RESULT_VARIABLE status OUTPUT_QUIET ERROR_VARIABLE stderr TIMEOUT 10)
if(NOT stderr MATCHES "HEJ \\$2A")
    message(FATAL_ERROR "--debug-port must also work for other commands: ${stderr}")
endif()
