# matnes-check frames --wav: the APU output of the project's own CC0 TROM `apu`
# as a mono 16-bit 48 kHz WAV, in both regions.
file(MAKE_DIRECTORY "${WORK}")
set(rom "${WORK}/apu.nes")
execute_process(COMMAND "${ASM}" "${SOURCE}" -o "${rom}"
    RESULT_VARIABLE status OUTPUT_VARIABLE stdout ERROR_VARIABLE stderr TIMEOUT 10)
if(NOT status EQUAL 0)
    message(FATAL_ERROR "Assembling apu failed: ${stdout}${stderr}")
endif()
foreach(region IN ITEMS ntsc pal)
    set(wav "${WORK}/apu-${region}.wav")
    execute_process(COMMAND "${CHECK}" frames --rom "${rom}" --frames 120 --ppm "${WORK}/apu-${region}.ppm"
        --wav "${wav}" --region ${region}
        RESULT_VARIABLE status OUTPUT_VARIABLE stdout ERROR_VARIABLE stderr TIMEOUT 60)
    if(NOT status EQUAL 0 OR NOT stderr MATCHES " wav=[^\n]* samples=([0-9]+)")
        message(FATAL_ERROR "frames --wav (${region}) failed: ${status}: ${stdout}${stderr}")
    endif()
    set(samples ${CMAKE_MATCH_1})
    # 120 pictures at ~60.1 (NTSC) or ~50.0 (PAL) per second.
    if(region STREQUAL "ntsc")
        set(low 95000)
        set(high 96500)
    else()
        set(low 114000)
        set(high 116000)
    endif()
    if(samples LESS low OR samples GREATER high)
        message(FATAL_ERROR "${region}: ${samples} samples, expected ${low}..${high}")
    endif()
    file(SIZE "${wav}" size)
    math(EXPR expected "44 + 2 * ${samples}")
    file(READ "${wav}" header LIMIT 44 HEX)
    # RIFF....WAVEfmt , 16, PCM 1, mono, 48000 Hz, 96000 B/s, align 2, 16 bits, data.
    if(NOT size EQUAL expected OR NOT header MATCHES
       "^52494646........57415645666d7420100000000100010080bb0000007701000200100064617461")
        message(FATAL_ERROR "${region}: bad WAV header ${header} (size ${size}, expected ${expected})")
    endif()
    # The tones are audible: some sample in the second half second is loud.
    file(READ "${wav}" middle OFFSET 48044 LIMIT 4000 HEX)
    if(NOT middle MATCHES "[0-9a-f][0-9a-f][1-7e-f][0-9a-f]")
        message(FATAL_ERROR "${region}: no sound in the WAV")
    endif()
endforeach()
execute_process(COMMAND "${CHECK}" run --rom "${rom}" --frames 1 --wav "${WORK}/x.wav"
    RESULT_VARIABLE status OUTPUT_VARIABLE stdout ERROR_VARIABLE stderr TIMEOUT 60)
if(status EQUAL 0)
    message(FATAL_ERROR "--wav outside frames was accepted")
endif()
