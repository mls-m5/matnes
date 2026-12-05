# Builds one TROM program with matnes-asm and runs it through the blargg RAM
# protocol in both regions. Sources are CC0 project programs, no game data.
file(MAKE_DIRECTORY "${WORK}")
set(rom "${WORK}/${NAME}.nes")
execute_process(COMMAND "${ASM}" "${SOURCE}" -o "${rom}"
    RESULT_VARIABLE status OUTPUT_VARIABLE stdout ERROR_VARIABLE stderr TIMEOUT 10)
if(NOT status EQUAL 0)
    message(FATAL_ERROR "Assembling ${NAME} failed: ${stdout}${stderr}")
endif()
foreach(region IN ITEMS ntsc pal)
    execute_process(COMMAND "${CHECK}" blargg --rom "${rom}" --max-cycles 20000000 --board nrom --region ${region}
        RESULT_VARIABLE status OUTPUT_VARIABLE stdout ERROR_VARIABLE stderr TIMEOUT 180) # Room for qemu.
    if(NOT status EQUAL 0 OR NOT stdout MATCHES "PASS: Blargg status 0" OR NOT stdout MATCHES "Passed")
        message(FATAL_ERROR "TROM ${NAME} (${region}) failed: ${status}: ${stdout}${stderr}")
    endif()
endforeach()
