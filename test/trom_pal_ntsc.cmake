# TROM pal-ntsc (CC0): the program measures CPU cycles per frame and must
# report NTSC/60 Hz on an NTSC machine and PAL/50 Hz on a PAL machine.
file(MAKE_DIRECTORY "${WORK}")
execute_process(COMMAND "${PNG2CHR}" "${SOURCE_DIR}/font.png" -o "${WORK}/font.chr"
    RESULT_VARIABLE status OUTPUT_QUIET ERROR_VARIABLE stderr TIMEOUT 10)
execute_process(COMMAND "${ASM}" "${SOURCE_DIR}/pal-ntsc.asm" -o "${WORK}/pal-ntsc.nes" --chr "${WORK}/font.chr"
    RESULT_VARIABLE status OUTPUT_VARIABLE stdout ERROR_VARIABLE stderr TIMEOUT 10)
if(NOT status EQUAL 0)
    message(FATAL_ERROR "matnes-asm failed: ${stdout}${stderr}")
endif()
foreach(case IN ITEMS "ntsc;NTSC;29[0-9][0-9][0-9];60" "pal;PAL;33[0-9][0-9][0-9];50")
    list(GET case 0 region)
    list(GET case 1 name)
    list(GET case 2 cycles)
    list(GET case 3 hz)
    execute_process(COMMAND "${CHECK}" blargg --rom "${WORK}/pal-ntsc.nes" --board nrom --region ${region}
        --max-cycles 3000000 --debug-port
        RESULT_VARIABLE status OUTPUT_VARIABLE stdout ERROR_VARIABLE stderr TIMEOUT 60)
    if(NOT status EQUAL 0 OR NOT stdout MATCHES "REGION ${name}\nCPU CYCLES/FRAME ${cycles}\nFRAME RATE ${hz} HZ\n\nPassed"
       OR NOT stderr MATCHES "REGION ${name}")
        message(FATAL_ERROR "pal-ntsc on ${region}: ${stdout}${stderr}")
    endif()
endforeach()
