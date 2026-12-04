# G: a replay with checkpoints matches its golden status file (own CC0 ROM),
# and a changed expectation is reported as the first differing checkpoint.
file(MAKE_DIRECTORY "${WORK}")
set(rom "${WORK}/controller.nes")
execute_process(COMMAND "${ASM}" "${SOURCE}" -o "${rom}" RESULT_VARIABLE status ERROR_VARIABLE err TIMEOUT 10)
if(NOT status EQUAL 0)
    message(FATAL_ERROR "assemble: ${err}")
endif()
execute_process(COMMAND "${CHECK}" replay --rom "${rom}" --play "${DATA}/controller.mnr"
    --checkpoints "${DATA}/controller.checkpoints" --expect "${DATA}/controller.golden" --out "${WORK}/actual.txt"
    RESULT_VARIABLE status ERROR_VARIABLE err TIMEOUT 30)
if(NOT status EQUAL 0 OR NOT err MATCHES "all checkpoints match")
    message(FATAL_ERROR "replay differs from the golden file: ${err}")
endif()
file(READ "${DATA}/controller.golden" golden)
string(REGEX REPLACE "(60 both-pads [^\n]* ram=)[0-9A-F]+" "\\10000000000000000" changed "${golden}")
file(WRITE "${WORK}/changed.golden" "${changed}")
execute_process(COMMAND "${CHECK}" replay --rom "${rom}" --play "${DATA}/controller.mnr"
    --checkpoints "${DATA}/controller.checkpoints" --expect "${WORK}/changed.golden" --out "${WORK}/actual2.txt"
    RESULT_VARIABLE status ERROR_VARIABLE err TIMEOUT 30)
if(NOT status EQUAL 1 OR NOT err MATCHES "first difference at checkpoint both-pads \\(frame 60\\)" OR NOT err MATCHES "ram: expected 0000000000000000")
    message(FATAL_ERROR "changed expectation not reported: ${status}: ${err}")
endif()
execute_process(COMMAND "${CHECK}" replay --rom "${SMOKE}" --play "${DATA}/controller.mnr"
    --checkpoints "${DATA}/controller.checkpoints" RESULT_VARIABLE status OUTPUT_QUIET ERROR_QUIET TIMEOUT 10)
if(NOT status EQUAL 1)
    message(FATAL_ERROR "a recording for another ROM must be refused")
endif()
