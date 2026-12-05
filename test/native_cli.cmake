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
# PI2: the GL renderer uses only the ES 2.0 subset. An ES 2.0 context
# (MATNES_GLES=2; Mesa is also capped at 2.0, otherwise it hands out a
# compatible 3.x context) and the default ES 3.0 one draw the same window
# picture: 768x720, the 256x240 picture at 3x.
foreach(gles IN ITEMS 2 3)
    set(ENV{MATNES_GLES} ${gles})
    if(gles EQUAL 2)
        set(ENV{MESA_GLES_VERSION_OVERRIDE} 2.0)
    endif()
    execute_process(COMMAND "${MATNES}" "${WORK}/native-controller.nes" --exit-after 30
        --screen-snapshot "${WORK}/screen-es${gles}.ppm"
        RESULT_VARIABLE status OUTPUT_VARIABLE out ERROR_VARIABLE err TIMEOUT 20)
    unset(ENV{MESA_GLES_VERSION_OVERRIDE})
    if(NOT status EQUAL 0 OR NOT err MATCHES "matnes: OpenGL ES [23]")
        message(FATAL_ERROR "screen snapshot with ES ${gles} failed: ${status}: ${out}${err}")
    endif()
    if(gles EQUAL 2 AND err MATCHES "Mesa" AND NOT err MATCHES "OpenGL ES 2\\.0 Mesa")
        message(FATAL_ERROR "Mesa did not give an ES 2.0 context: ${err}")
    endif()
endforeach()
unset(ENV{MATNES_GLES})
file(SIZE "${WORK}/screen-es2.ppm" size)
if(NOT size EQUAL 1658895)
    message(FATAL_ERROR "screen snapshot has the wrong size: ${size}")
endif()
file(SHA256 "${WORK}/screen-es2.ppm" es2)
file(SHA256 "${WORK}/screen-es3.ppm" es3)
if(NOT es2 STREQUAL es3)
    message(FATAL_ERROR "ES 2.0 and ES 3.0 draw different pictures")
endif()
# The window opens a zipped ROM like the plain file (same picture and RAM).
file(REMOVE "${WORK}/native-controller.zip")
execute_process(COMMAND "${CMAKE_COMMAND}" -E tar cf native-controller.zip --format=zip native-controller.nes
    WORKING_DIRECTORY "${WORK}")
execute_process(COMMAND "${MATNES}" "${WORK}/native-controller.zip" --exit-after 30
    --screen-snapshot "${WORK}/screen-zip.ppm"
    RESULT_VARIABLE status OUTPUT_VARIABLE out ERROR_VARIABLE err TIMEOUT 20)
if(NOT status EQUAL 0 OR NOT out MATCHES "pictures=30 \\$0010=00 00 [0-9A-F][0-9A-F] 78 \\$6000=00")
    message(FATAL_ERROR "native zipped ROM failed: ${status}: ${out}${err}")
endif()
file(SHA256 "${WORK}/screen-zip.ppm" zipped)
if(NOT zipped STREQUAL es3)
    message(FATAL_ERROR "the zipped ROM draws a different picture")
endif()
# An unknown mapper 69 dump (our own FME-7 TROM is in no dump table): without
# a choice the window names the command; --board/--region starts it and is
# remembered per game, so the next start needs no flags.
execute_process(COMMAND "${PNG2CHR}" "${TESTS_DIR}/fme7_chr.png" -o "${WORK}/native-fme7.chr" OUTPUT_QUIET)
execute_process(COMMAND "${ASM}" "${TESTS_DIR}/fme7.asm" -o "${WORK}/native-fme7.nes" --fme7 128 --chr "${WORK}/native-fme7.chr"
    RESULT_VARIABLE status OUTPUT_QUIET ERROR_VARIABLE err)
if(NOT status EQUAL 0)
    message(FATAL_ERROR "assembling the FME-7 TROM failed: ${err}")
endif()
execute_process(COMMAND "${MATNES}" "${WORK}/native-fme7.nes" --exit-after 5
    RESULT_VARIABLE status OUTPUT_QUIET ERROR_VARIABLE err TIMEOUT 20)
if(status EQUAL 0 OR NOT err MATCHES "unknown mapper 69 dump" OR NOT err MATCHES "matnes --board fme7 --region ntsc")
    message(FATAL_ERROR "unknown mapper 69 dump not explained: ${status}: ${err}")
endif()
execute_process(COMMAND "${MATNES}" "${WORK}/native-fme7.nes" --board 5b --exit-after 5
    RESULT_VARIABLE status OUTPUT_QUIET ERROR_VARIABLE err TIMEOUT 20)
if(status EQUAL 0 OR NOT err MATCHES "--board needs --region ntsc or pal")
    message(FATAL_ERROR "--board without a region accepted: ${err}")
endif()
execute_process(COMMAND "${MATNES}" "${WORK}/native-fme7.nes" --board fme7 --region pal --exit-after 30
    RESULT_VARIABLE status OUTPUT_VARIABLE out ERROR_VARIABLE err TIMEOUT 20)
if(NOT status EQUAL 0 OR NOT err MATCHES "board fme7 pal \\(chosen for this game\\)" OR NOT err MATCHES "board=fme7 \\(explicit profile, explicit\\) region=pal")
    message(FATAL_ERROR "--board fme7 --region pal failed: ${status}: ${out}${err}")
endif()
execute_process(COMMAND "${MATNES}" "${WORK}/native-fme7.nes" --exit-after 30
    RESULT_VARIABLE status OUTPUT_VARIABLE out ERROR_VARIABLE err TIMEOUT 20)
if(NOT status EQUAL 0 OR NOT err MATCHES "board fme7 pal \\(chosen for this game\\)")
    message(FATAL_ERROR "the chosen board was not remembered: ${status}: ${out}${err}")
endif()
# A 30 Hz display (MATNES_SIMULATE_HZ paces the loop like one): two pictures
# per refresh, so 60 pictures take about 30 presentations, not 60.
set(ENV{MATNES_SIMULATE_HZ} 30)
execute_process(COMMAND "${MATNES}" "${WORK}/native-controller.nes" --region 60hz --exit-after 60
    RESULT_VARIABLE status OUTPUT_VARIABLE out ERROR_VARIABLE err TIMEOUT 20)
unset(ENV{MATNES_SIMULATE_HZ})
if(NOT status EQUAL 0 OR NOT out MATCHES "pictures=60 " OR NOT err MATCHES "presentations ([0-9]+) new")
    message(FATAL_ERROR "simulated 30 Hz run failed: ${status}: ${out}${err}")
endif()
string(REGEX MATCH "presentations ([0-9]+) new" match "${err}")
if(CMAKE_MATCH_1 GREATER 36)
    message(FATAL_ERROR "30 Hz display: ${CMAKE_MATCH_1} presentations for 60 pictures (expected about 30)")
endif()

# A saved audio output that is not connected: default sound, said on stderr.
file(WRITE "${WORK}/native-config/display.txt" "scale fill\naudio-output Gone USB Device, USB Audio\n")
execute_process(COMMAND "${MATNES}" "${SMOKE}" --exit-after 5
    RESULT_VARIABLE status OUTPUT_VARIABLE out ERROR_VARIABLE err TIMEOUT 20)
if(NOT status EQUAL 0 OR NOT out MATCHES "pictures=5"
   OR NOT err MATCHES "saved audio output \"Gone USB Device, USB Audio\" is not connected")
    message(FATAL_ERROR "missing audio output fallback: ${status}: ${out}${err}")
endif()
# Pixel smoothing (presentation only): each mode draws on the ES 2.0 path with
# the GPU scaler, matching the CPU reference exactly; the
# rounded and smooth pictures differ from sharp and from each other, and the
# choice is saved (so it is set back to sharp at the end).
set(ENV{MATNES_GLES} 2)
foreach(pixels rounded smooth)
    execute_process(COMMAND "${MATNES}" "${WORK}/native-controller.nes" --exit-after 30 --pixels ${pixels}
        --screen-snapshot "${WORK}/screen-${pixels}.ppm"
        RESULT_VARIABLE status OUTPUT_VARIABLE out ERROR_VARIABLE err TIMEOUT 20)
    if(NOT status EQUAL 0 OR NOT err MATCHES "matnes: pixels ${pixels}, 2x scaling on the GPU")
        message(FATAL_ERROR "--pixels ${pixels} failed: ${status}: ${out}${err}")
    endif()
    # The GPU pass gives exactly the CPU reference's pixels.
    if(NOT err MATCHES "matnes: pixels ${pixels}, 0 of 245760 scaled pixels differ from the CPU reference")
        message(FATAL_ERROR "--pixels ${pixels}: the GPU scaling differs from the CPU reference: ${err}")
    endif()
    file(SIZE "${WORK}/screen-${pixels}.ppm" size)
    if(NOT size EQUAL 1658895)
        message(FATAL_ERROR "--pixels ${pixels}: snapshot has the wrong size: ${size}")
    endif()
    file(SHA256 "${WORK}/screen-${pixels}.ppm" hash_${pixels})
    if(hash_${pixels} STREQUAL es2)
        message(FATAL_ERROR "--pixels ${pixels} draws the same picture as sharp")
    endif()
endforeach()
if(hash_rounded STREQUAL hash_smooth)
    message(FATAL_ERROR "rounded and smooth draw the same picture")
endif()
file(READ "${WORK}/native-config/display.txt" saved)
if(NOT saved MATCHES "pixels smooth")
    message(FATAL_ERROR "the pixels choice was not saved: ${saved}")
endif()
execute_process(COMMAND "${MATNES}" "${WORK}/native-controller.nes" --exit-after 2 --pixels sharp
    RESULT_VARIABLE status OUTPUT_QUIET ERROR_QUIET TIMEOUT 20)
unset(ENV{MATNES_GLES})
