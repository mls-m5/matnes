# TROM fme7 (CC0): build with matnes-png2chr + matnes-asm --fme7, check the
# blargg verdict, then the IRQ split in the picture (NTSC).
file(MAKE_DIRECTORY "${WORK}")
execute_process(COMMAND "${PNG2CHR}" "${SOURCE_DIR}/fme7_chr.png" -o "${WORK}/fme7.chr"
    RESULT_VARIABLE status OUTPUT_QUIET ERROR_VARIABLE stderr TIMEOUT 10)
if(NOT status EQUAL 0)
    message(FATAL_ERROR "png2chr failed: ${stderr}")
endif()
execute_process(COMMAND "${ASM}" "${SOURCE_DIR}/fme7.asm" -o "${WORK}/fme7.nes" --fme7 128 --chr "${WORK}/fme7.chr"
    RESULT_VARIABLE status OUTPUT_VARIABLE stdout ERROR_VARIABLE stderr TIMEOUT 10)
if(NOT status EQUAL 0 OR NOT stdout MATCHES "mapper 69, 131072-byte PRG, 8192-byte CHR-ROM")
    message(FATAL_ERROR "matnes-asm --fme7 failed: ${stdout}${stderr}")
endif()
execute_process(COMMAND "${CHECK}" blargg --rom "${WORK}/fme7.nes" --board fme7 --region ntsc --max-cycles 5000000
    RESULT_VARIABLE status OUTPUT_VARIABLE stdout ERROR_VARIABLE stderr TIMEOUT 60)
if(NOT status EQUAL 0 OR NOT stdout MATCHES "Passed")
    message(FATAL_ERROR "TROM fme7 failed: ${stdout}${stderr}")
endif()
execute_process(COMMAND "${CHECK}" frames --rom "${WORK}/fme7.nes" --board fme7 --region ntsc --frames 120
    --ppm "${WORK}/fme7.ppm" RESULT_VARIABLE status OUTPUT_QUIET ERROR_VARIABLE stderr TIMEOUT 60)
if(NOT status EQUAL 0)
    message(FATAL_ERROR "frames failed: ${stderr}")
endif()
function(pixel x y out)
    math(EXPR offset "15 + (${y} * 256 + ${x}) * 3")
    file(READ "${WORK}/fme7.ppm" rgb OFFSET ${offset} LIMIT 3 HEX)
    set(${out} "${rgb}" PARENT_SCOPE)
endfunction()
pixel(100 120 above)   # Empty row above the split: black.
pixel(100 200 below0)  # Below the split: striped banks 4-7 (rows alternate).
pixel(100 201 below1)
if(NOT above STREQUAL "000000" OR below0 STREQUAL below1)
    message(FATAL_ERROR "No IRQ split visible: above=${above} below=${below0}/${below1}")
endif()
