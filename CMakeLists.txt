cmake_minimum_required(VERSION 3.25)
project(matnes LANGUAGES CXX)

# A plain `cmake -S . -B build` gives a fast build: Release unless a build type
# is chosen (single-config generators). Debug is several times slower and
# cannot keep up with a full-speed game (H).
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type (Release by default)" FORCE)
endif()

# H: link-time optimisation inlines the small per-cycle calls across files
# (APU outputs, PPU/bus seams): about 17 % faster per emulated picture on x86
# with identical replay hashes (docs/performance.md). Release builds only.
option(MATNES_LTO "Use link-time optimisation for Release builds" ON)
include(CheckIPOSupported)
if(MATNES_LTO AND CMAKE_BUILD_TYPE STREQUAL "Release")
    check_ipo_supported(RESULT matnes_ipo_supported OUTPUT matnes_ipo_message LANGUAGES CXX)
    if(matnes_ipo_supported)
        set(CMAKE_INTERPROCEDURAL_OPTIMIZATION ON)
        if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
            # GCC's whole-program view reports std::string::push_back in the
            # savestate writer as a memcpy overflow (a known false positive).
            add_link_options(-Wno-stringop-overflow)
        endif()
    else()
        message(STATUS "LTO not supported: ${matnes_ipo_message}")
    endif()
endif()

# PI1: fully static programs (cross builds tested under qemu, copied to a Pi).
option(MATNES_STATIC "Link the programs statically" OFF)
if(MATNES_STATIC)
    set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} -static")
endif()
# Windows gives the main thread a 1 MiB stack (Linux 8 MiB); an NesPpu alone
# is about 600 KiB, so tests that keep one on the stack crashed there.
if(WIN32 AND (MINGW OR CMAKE_CXX_COMPILER_ID STREQUAL "GNU" OR CMAKE_CXX_COMPILER_ID STREQUAL "Clang"))
    set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} -Wl,--stack,16777216")
elseif(MSVC)
    set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} /STACK:16777216")
endif()

option(MATNES_BUILD_GUI "Build the native SDL/OpenGL frontend" ON)
option(MATNES_BUILD_PPU_DEMO "Build the legacy MatGui PPU demo" OFF)
include(CTest)

add_library(matnes_core STATIC
    src/cpu.cpp
    src/loadnes.cpp
    src/cartridge.cpp
    src/board_profile.cpp
    src/mapper69.cpp
    src/mapper_mmc1.cpp
    src/mapper_discrete.cpp
    src/mapper_action53.cpp
    src/mapper_mmc3.cpp
    src/mapper_mmc2.cpp
    src/mapper_vrc24.cpp
    src/mapper_mmc5.cpp
    src/sunsoft5b.cpp
    src/save_ram.cpp
    src/pixel_scaler.cpp
    src/apu2a03.cpp
    src/machine.cpp
    src/cpu_io_map.cpp
    src/nes_ppu.cpp
    src/emulator_session.cpp
    src/audio_output.cpp
    src/state_tools.cpp
    src/checkpoints.cpp
    src/input_config.cpp
    src/frontend_menu.cpp
    src/audio_devices.cpp
    src/launcher.cpp
    src/debug_view.cpp
    src/screen_frames.cpp
    src/diagnostics.cpp
    src/assembler.cpp
    src/assembler_rom.cpp
    src/symbols.cpp
    src/debug_tools.cpp
    src/png_indexed.cpp
    src/inflate.cpp
    src/zip_reader.cpp
    src/rom_file.cpp
    src/battery_saver.cpp
    src/display_modes.cpp
    src/chr_tiles.cpp
    src/png_writer.cpp
    src/sprite_dump.cpp
    src/level_map.cpp
    src/graphics_tools.cpp
    src/savestate.cpp
    src/recording.cpp
)
target_include_directories(matnes_core PUBLIC src)
# Version from git describe, regenerated on every build (see the script).
set(MATNES_VERSION_HEADER "${CMAKE_CURRENT_BINARY_DIR}/generated/matnes_version.h")
add_custom_target(matnes_version
    COMMAND ${CMAKE_COMMAND} -DSOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR} -DOUTPUT=${MATNES_VERSION_HEADER}
            -DBUILD_TYPE=${CMAKE_BUILD_TYPE}
            -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/matnes_version.cmake
    BYPRODUCTS ${MATNES_VERSION_HEADER}
    COMMENT "Checking the matnes version")
add_dependencies(matnes_core matnes_version)
target_include_directories(matnes_core PUBLIC "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_compile_features(matnes_core PUBLIC cxx_std_20)

if(NOT EMSCRIPTEN)
    add_executable(matnes-check src/check_main.cpp src/bench.cpp)
    # Build identity for `matnes-check bench` reports (single-config generators).
    string(TOUPPER "${CMAKE_BUILD_TYPE}" matnes_build_type_upper)
    target_compile_definitions(matnes-check PRIVATE
        MATNES_BUILD_TYPE="${CMAKE_BUILD_TYPE}"
        MATNES_CXX_FLAGS="${CMAKE_CXX_FLAGS} ${CMAKE_CXX_FLAGS_${matnes_build_type_upper}}"
        MATNES_LTO_ENABLED=$<BOOL:${CMAKE_INTERPROCEDURAL_OPTIMIZATION}>)
    target_link_libraries(matnes-check PRIVATE matnes_core)
    # LR1: the libretro core (matnes_libretro.so/.dll/.dylib). It links a
    # position-independent copy of the core so the executables keep theirs.
    option(MATNES_BUILD_LIBRETRO "Build the libretro core for RetroArch" ON)
    if(MATNES_BUILD_LIBRETRO)
        get_target_property(matnes_core_sources matnes_core SOURCES)
        add_library(matnes_core_pic STATIC ${matnes_core_sources})
        add_dependencies(matnes_core_pic matnes_version)
        target_include_directories(matnes_core_pic PUBLIC src "${CMAKE_CURRENT_BINARY_DIR}/generated")
        target_compile_features(matnes_core_pic PUBLIC cxx_std_20)
        set_target_properties(matnes_core_pic PROPERTIES POSITION_INDEPENDENT_CODE ON CXX_VISIBILITY_PRESET hidden
                              VISIBILITY_INLINES_HIDDEN ON)
        add_library(matnes_libretro SHARED src/libretro_core.cpp)
        target_include_directories(matnes_libretro PRIVATE lib/libretro)
        target_link_libraries(matnes_libretro PRIVATE matnes_core_pic)
        # Only the RETRO_API functions are exported (libretro.h marks them).
        set_target_properties(matnes_libretro PROPERTIES PREFIX "" CXX_VISIBILITY_PRESET hidden
                              VISIBILITY_INLINES_HIDDEN ON)
    endif()
    add_executable(matnes-asm src/asm_main.cpp)
    target_link_libraries(matnes-asm PRIVATE matnes_core)
    add_executable(matnes-png2chr src/png2chr_main.cpp)
    target_link_libraries(matnes-png2chr PRIVATE matnes_core)

    # Rostbit, the project's own game (examples/game, all rights reserved).
    set(rostbit_dir "${CMAKE_CURRENT_BINARY_DIR}/rostbit")
    set(rostbit_rom "${rostbit_dir}/rostbit.nes")
    file(GLOB rostbit_sources CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/examples/game/*.asm" "${CMAKE_CURRENT_SOURCE_DIR}/examples/game/*.inc"
        "${CMAKE_CURRENT_SOURCE_DIR}/examples/game/src/*.asm" "${CMAKE_CURRENT_SOURCE_DIR}/examples/lib/debug.asm")
    add_custom_command(OUTPUT "${rostbit_dir}/rostbit.chr"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${rostbit_dir}"
        COMMAND matnes-png2chr "${CMAKE_CURRENT_SOURCE_DIR}/examples/game/art/rostbit.png" -o "${rostbit_dir}/rostbit.chr"
        DEPENDS matnes-png2chr "${CMAKE_CURRENT_SOURCE_DIR}/examples/game/art/rostbit.png"
        VERBATIM)
    add_custom_command(OUTPUT "${rostbit_rom}" "${rostbit_dir}/rostbit.sym"
        COMMAND matnes-asm "${CMAKE_CURRENT_SOURCE_DIR}/examples/game/rostbit.asm" -o "${rostbit_rom}"
            --nrom 256 --chr "${rostbit_dir}/rostbit.chr" --mirroring vertical --symbols "${rostbit_dir}/rostbit.sym"
        DEPENDS matnes-asm "${rostbit_dir}/rostbit.chr" ${rostbit_sources}
        VERBATIM)
    add_custom_target(rostbit ALL DEPENDS "${rostbit_rom}")

    # Releases ship the project's own programs (Rostbit and the CC0 TROM test
    # programs) so the ROM list is never empty; no other ROM is ever bundled.
    set(bundled_rom_dir "${CMAKE_CURRENT_BINARY_DIR}/bundled-roms")
    set(bundled_roms "")
    foreach(trom IN ITEMS apu controller palette background scroll sprites sprite0 latency)
        set(out "${bundled_rom_dir}/TROM ${trom}.nes")
        add_custom_command(OUTPUT "${out}"
            COMMAND ${CMAKE_COMMAND} -E make_directory "${bundled_rom_dir}"
            COMMAND matnes-asm "${CMAKE_CURRENT_SOURCE_DIR}/examples/tests/${trom}.asm" -o "${out}"
            DEPENDS matnes-asm "${CMAKE_CURRENT_SOURCE_DIR}/examples/tests/${trom}.asm"
            VERBATIM)
        list(APPEND bundled_roms "${out}")
    endforeach()
    add_custom_command(OUTPUT "${bundled_rom_dir}/TROM pal-ntsc.nes"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${bundled_rom_dir}"
        COMMAND matnes-png2chr "${CMAKE_CURRENT_SOURCE_DIR}/examples/tests/font.png" -o "${bundled_rom_dir}/font.chr"
        COMMAND matnes-asm "${CMAKE_CURRENT_SOURCE_DIR}/examples/tests/pal-ntsc.asm" -o "${bundled_rom_dir}/TROM pal-ntsc.nes"
            --chr "${bundled_rom_dir}/font.chr"
        DEPENDS matnes-asm matnes-png2chr "${CMAKE_CURRENT_SOURCE_DIR}/examples/tests/pal-ntsc.asm"
            "${CMAKE_CURRENT_SOURCE_DIR}/examples/tests/font.png"
        VERBATIM)
    list(APPEND bundled_roms "${bundled_rom_dir}/TROM pal-ntsc.nes")
    add_custom_target(bundled_roms ALL DEPENDS ${bundled_roms})
endif()

if(EMSCRIPTEN)
    # PI3/WASM: native WebAssembly exception handling instead of Emscripten's
    # JS-based emulation (every call that may throw went through JS).
    option(MATNES_WASM_EXCEPTIONS "Use -fwasm-exceptions instead of JS exception emulation" ON)
    if(MATNES_WASM_EXCEPTIONS)
        set(matnes_exception_flag -fwasm-exceptions)
    else()
        set(matnes_exception_flag -fexceptions)
    endif()
    set(site_dir "${CMAKE_CURRENT_BINARY_DIR}/site")
    add_executable(matnes src/web_main.cpp src/screen_renderer.cpp)
    set_target_properties(matnes PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "${site_dir}"
        SUFFIX ".js"
    )
    target_link_libraries(matnes PRIVATE matnes_core)
    # WEBBDEMO: the page starts this own program; its source is assembled in WASM.
    set(MATNES_WEB_DEMO_PATH examples/tests/controller.asm)
    file(READ "${CMAKE_CURRENT_SOURCE_DIR}/${MATNES_WEB_DEMO_PATH}" MATNES_WEB_DEMO_SOURCE)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/${MATNES_WEB_DEMO_PATH}")
    configure_file(src/web_demo_rom.h.in "${CMAKE_CURRENT_BINARY_DIR}/generated/web_demo_rom.h" @ONLY)
    target_include_directories(matnes PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
    target_compile_options(matnes_core PUBLIC ${matnes_exception_flag})
    target_link_options(matnes PRIVATE
        --no-entry
        ${matnes_exception_flag}
        -sMODULARIZE=1
        -sEXPORT_NAME=createMatnes
        -sEXPORTED_FUNCTIONS=_malloc,_free
        -sEXPORTED_RUNTIME_METHODS=HEAPU8,UTF8ToString
        -sALLOW_MEMORY_GROWTH=1
        -sMIN_WEBGL_VERSION=1
        -sMAX_WEBGL_VERSION=2
    )
    # PI3/WASM: matnes-check for Node (reads ROMs and recordings through
    # NODERAWFS), built with the web page's core flags, so `bench` measures
    # the browser's emulation code: node build/wasm/matnes-check-node.js bench ...
    add_executable(matnes-check-node src/check_main.cpp src/bench.cpp)
    target_link_libraries(matnes-check-node PRIVATE matnes_core)
    target_link_options(matnes-check-node PRIVATE ${matnes_exception_flag} -sNODERAWFS=1 -sENVIRONMENT=node
                        -sALLOW_MEMORY_GROWTH=1 -sEXIT_RUNTIME=1 -sSTACK_SIZE=8MB)
    set_target_properties(matnes-check-node PROPERTIES SUFFIX ".js")
    string(TOUPPER "${CMAKE_BUILD_TYPE}" matnes_build_type_upper)
    target_compile_definitions(matnes-check-node PRIVATE
        MATNES_BUILD_TYPE="${CMAKE_BUILD_TYPE}"
        MATNES_CXX_FLAGS="${CMAKE_CXX_FLAGS} ${CMAKE_CXX_FLAGS_${matnes_build_type_upper}}"
        MATNES_LTO_ENABLED=$<BOOL:${CMAKE_INTERPROCEDURAL_OPTIMIZATION}>)
    # WEBBDEMO menu: sources of Rostbit and the TROM programs, assembled in the
    # browser (web_main.cpp matnes_build_program). Includes stay relative.
    foreach(dir IN ITEMS game lib tests)
        target_link_options(matnes PRIVATE
            "SHELL:--embed-file ${CMAKE_CURRENT_SOURCE_DIR}/examples/${dir}@/programs/${dir}")
    endforeach()
    target_link_options(matnes PRIVATE "SHELL:--exclude-file *.py")
    file(GLOB_RECURSE web_program_files CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/examples/game/*" "${CMAKE_CURRENT_SOURCE_DIR}/examples/lib/*"
        "${CMAKE_CURRENT_SOURCE_DIR}/examples/tests/*")
    set_target_properties(matnes PROPERTIES LINK_DEPENDS "${web_program_files}")
    foreach(asset IN ITEMS index.html app.js touch.js pwa.js manifest.json matnes-pixel.ttf examples/ram-smoke.nes
                           icons/icon-192.png icons/icon-512.png icons/icon-maskable-512.png)
        configure_file("web/${asset}" "${site_dir}/${asset}" COPYONLY)
    endforeach()
    # Installable web app: sw.js carries the build's version (a new worker and
    # cache per version; the page offers the update).
    add_custom_command(TARGET matnes POST_BUILD
        COMMAND ${CMAKE_COMMAND} -DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/web/sw.js -DOUTPUT=${site_dir}/sw.js
                -DVERSION_HEADER=${MATNES_VERSION_HEADER}
                -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/web_service_worker.cmake
        COMMENT "Writing the versioned service worker")
elseif(MATNES_BUILD_GUI)
    find_package(SDL2 CONFIG REQUIRED)
    find_path(MATNES_GLES_INCLUDE_DIR NAMES GLES2/gl2.h REQUIRED) # PI2: the ES 2.0 subset
    find_library(MATNES_GLES_LIBRARY NAMES GLESv2 REQUIRED)
    add_executable(matnes src/desktop_main.cpp src/screen_renderer.cpp)
    target_include_directories(matnes PRIVATE "${MATNES_GLES_INCLUDE_DIR}")
    target_link_libraries(matnes PRIVATE matnes_core SDL2::SDL2main SDL2::SDL2 "${MATNES_GLES_LIBRARY}")
endif()

if(MATNES_BUILD_PPU_DEMO AND NOT EMSCRIPTEN)
    find_package(SDL2_image CONFIG REQUIRED)

    function(matnes_add_matgui)
        # Only register matnes tests in this build, not MatGui's own tests.
        set(BUILD_TESTING OFF)
        set(NO_BUILD_TESTING ON)
        add_subdirectory(lib/matgui EXCLUDE_FROM_ALL)
    endfunction()
    matnes_add_matgui()

    add_executable(matnes_ppu_demo
        src/main.cpp
        src/ppuview.cpp
        src/apu.cpp
    )
    target_link_libraries(matnes_ppu_demo PRIVATE matnes_core MatGui SDL2_image::SDL2_image)
endif()

if(BUILD_TESTING AND NOT EMSCRIPTEN)
    add_library(matnes_test_main STATIC test/mls-unit-test/test_main.cpp)
    target_compile_features(matnes_test_main PUBLIC cxx_std_20)

    foreach(test_name IN ITEMS
            cpu_tick
            cpu_register
            instruction
            nrom
            screen_frames
            trace
            opcode
            cpu_semantics
            cpu_bus
            cpu_io_map
            diagnostics
            assembler
            assembler_program
            assembler_asm4
            assembler_rom
            cartridge
            machine
            mapper69
            mapper_mmc1
            mapper_discrete
            mapper_mmc3
            mapper_mmc2
            mapper_vrc24
            mapper_mmc5
            sunsoft5b
            save_ram
            pixel_scaler
            board_profile
            nes2_header
            apu2a03
            debug_tools
            savestate
            recording
            dmc
            unofficial
            chr
            assembler_nrom
            mapper_action53
            timing
            ppu_registers
            ppu_render
            ppu_sprites
            controller
            emulator_session
            debug_view
            audio_output
            session_state
            presentation
            version
            checkpoints
            input_config
            frontend_menu
            latency
            launcher
            zip
            battery_saver
            display_modes
            graphics_dump
        )
        add_executable(${test_name}_test test/${test_name}_test.cpp)
        target_link_libraries(${test_name}_test PRIVATE matnes_core matnes_test_main)
        add_test(NAME ${test_name} COMMAND ${test_name}_test)
    endforeach()
    foreach(test_name IN ITEMS nrom trace emulator_session debug_view)
        target_compile_definitions(${test_name}_test PRIVATE
            MATNES_EXAMPLE_ROM="${CMAKE_CURRENT_SOURCE_DIR}/web/examples/ram-smoke.nes"
        )
    endforeach()
    # The CMake-script tests start the tools themselves. When cross-compiling
    # they get small wrappers that run each tool through
    # CMAKE_CROSSCOMPILING_EMULATOR (qemu), so no binfmt registration is needed.
    function(matnes_tool_path out target)
        if(CMAKE_CROSSCOMPILING AND CMAKE_CROSSCOMPILING_EMULATOR)
            set(emulator "")
            foreach(part IN LISTS CMAKE_CROSSCOMPILING_EMULATOR)
                string(APPEND emulator " \"${part}\"")
            endforeach()
            set(wrapper "${CMAKE_CURRENT_BINARY_DIR}/emulated/${target}")
            file(GENERATE OUTPUT "${wrapper}"
                CONTENT "#!/bin/sh\nexec${emulator} \"$<TARGET_FILE:${target}>\" \"$@\"\n"
                FILE_PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE)
            set(${out} "${wrapper}" PARENT_SCOPE)
        else()
            set(${out} "$<TARGET_FILE:${target}>" PARENT_SCOPE)
        endif()
    endfunction()
    matnes_tool_path(matnes_check_tool matnes-check)
    matnes_tool_path(matnes_asm_tool matnes-asm)
    matnes_tool_path(matnes_png2chr_tool matnes-png2chr)
    if(MATNES_BUILD_LIBRETRO)
        add_executable(libretro_test test/libretro_test.cpp)
        target_include_directories(libretro_test PRIVATE lib/libretro)
        target_link_libraries(libretro_test PRIVATE matnes_test_main ${CMAKE_DL_LIBS})
        add_dependencies(libretro_test matnes_libretro)
        target_compile_definitions(libretro_test PRIVATE
            MATNES_LIBRETRO_PATH="$<TARGET_FILE:matnes_libretro>"
            MATNES_EXAMPLE_ROM="${CMAKE_CURRENT_SOURCE_DIR}/web/examples/ram-smoke.nes")
        add_test(NAME libretro COMMAND libretro_test)
    endif()
    add_test(NAME check_cli COMMAND ${CMAKE_COMMAND}
        -DCHECK=${matnes_check_tool}
        -DROM=${CMAKE_CURRENT_SOURCE_DIR}/web/examples/ram-smoke.nes
        -P ${CMAKE_CURRENT_SOURCE_DIR}/test/check_cli.cmake)
    set_tests_properties(check_cli PROPERTIES TIMEOUT 10)
    add_test(NAME zip_cli COMMAND ${CMAKE_COMMAND}
        -DCHECK=${matnes_check_tool}
        -DROM=${CMAKE_CURRENT_SOURCE_DIR}/web/examples/ram-smoke.nes
        -DWORK=${CMAKE_CURRENT_BINARY_DIR}/zip-cli
        -P ${CMAKE_CURRENT_SOURCE_DIR}/test/zip_cli.cmake)
    set_tests_properties(zip_cli PROPERTIES TIMEOUT 30)

    set(asm_test_work "${CMAKE_CURRENT_BINARY_DIR}/asm-cli-fixture")
    set(asm_test_rom "${asm_test_work}/ram-smoke.nes")
    target_compile_definitions(assembler_rom_test PRIVATE MATNES_GENERATED_ROM="${asm_test_rom}")
    add_dependencies(assembler_rom_test matnes-asm)
    add_test(NAME assembler_cli COMMAND ${CMAKE_COMMAND}
        -DASM=${matnes_asm_tool}
        -DSOURCE=${CMAKE_CURRENT_SOURCE_DIR}/examples/ram-smoke.asm
        -DWORK=${asm_test_work} -DOUTPUT=${asm_test_rom}
        -P ${CMAKE_CURRENT_SOURCE_DIR}/test/assembler_cli.cmake)
    set_tests_properties(assembler_cli PROPERTIES FIXTURES_SETUP assembled_rom TIMEOUT 30)
    set_tests_properties(assembler_rom PROPERTIES FIXTURES_REQUIRED assembled_rom)

    # TROM: CC0 per-feature test programs in examples/tests/.
    foreach(trom IN ITEMS apu controller palette background scroll sprites sprite0 latency)
        add_test(NAME trom_${trom} COMMAND ${CMAKE_COMMAND}
            -DASM=${matnes_asm_tool} -DCHECK=${matnes_check_tool} -DNAME=${trom}
            -DSOURCE=${CMAKE_CURRENT_SOURCE_DIR}/examples/tests/${trom}.asm
            -DWORK=${CMAKE_CURRENT_BINARY_DIR}/trom
            -P ${CMAKE_CURRENT_SOURCE_DIR}/test/trom.cmake)
        set_tests_properties(trom_${trom} PROPERTIES TIMEOUT 400)
    endforeach()
    target_compile_definitions(savestate_test PRIVATE MATNES_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    target_compile_definitions(debug_tools_test PRIVATE
        MATNES_TROM_DEBUG="${CMAKE_CURRENT_SOURCE_DIR}/examples/tests/debug.asm")
    add_test(NAME trom_pixels COMMAND ${CMAKE_COMMAND}
        -DASM=${matnes_asm_tool} -DCHECK=${matnes_check_tool}
        -DSOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}/examples/tests -DWORK=${CMAKE_CURRENT_BINARY_DIR}/trom-pixels
        -P ${CMAKE_CURRENT_SOURCE_DIR}/test/trom_pixels.cmake)
    set_tests_properties(trom_pixels PROPERTIES TIMEOUT 300)
    add_test(NAME wav_cli COMMAND ${CMAKE_COMMAND}
        -DASM=${matnes_asm_tool} -DCHECK=${matnes_check_tool}
        -DSOURCE=${CMAKE_CURRENT_SOURCE_DIR}/examples/tests/apu.asm -DWORK=${CMAKE_CURRENT_BINARY_DIR}/wav-cli
        -P ${CMAKE_CURRENT_SOURCE_DIR}/test/wav_cli.cmake)
    set_tests_properties(wav_cli PROPERTIES TIMEOUT 120)
    add_test(NAME trom_fme7 COMMAND ${CMAKE_COMMAND}
        -DASM=${matnes_asm_tool} -DCHECK=${matnes_check_tool} -DPNG2CHR=${matnes_png2chr_tool}
        -DSOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}/examples/tests -DWORK=${CMAKE_CURRENT_BINARY_DIR}/trom-fme7
        -P ${CMAKE_CURRENT_SOURCE_DIR}/test/trom_fme7.cmake)
    set_tests_properties(trom_fme7 PROPERTIES TIMEOUT 120)
    add_test(NAME trom_pal_ntsc COMMAND ${CMAKE_COMMAND}
        -DASM=${matnes_asm_tool} -DCHECK=${matnes_check_tool} -DPNG2CHR=${matnes_png2chr_tool}
        -DSOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}/examples/tests -DWORK=${CMAKE_CURRENT_BINARY_DIR}/trom-pal-ntsc
        -P ${CMAKE_CURRENT_SOURCE_DIR}/test/trom_pal_ntsc.cmake)
    set_tests_properties(trom_pal_ntsc PROPERTIES TIMEOUT 120)
    add_test(NAME asm5_cli COMMAND ${CMAKE_COMMAND}
        -DASM=${matnes_asm_tool} -DCHECK=${matnes_check_tool} -DPNG2CHR=${matnes_png2chr_tool}
        -DSOURCE=${CMAKE_CURRENT_SOURCE_DIR}/examples/tests/chr.asm
        -DPNG=${CMAKE_CURRENT_SOURCE_DIR}/examples/tests/chr.png
        -DWORK=${CMAKE_CURRENT_BINARY_DIR}/asm5-cli
        -P ${CMAKE_CURRENT_SOURCE_DIR}/test/asm5_cli.cmake)
    set_tests_properties(asm5_cli PROPERTIES TIMEOUT 120)
    add_test(NAME rostbit COMMAND ${CMAKE_COMMAND}
        -DCHECK=${matnes_check_tool} -DROM=${rostbit_rom} -DWORK=${CMAKE_CURRENT_BINARY_DIR}/rostbit-test
        -P ${CMAKE_CURRENT_SOURCE_DIR}/test/rostbit.cmake)
    set_tests_properties(rostbit PROPERTIES TIMEOUT 600)
    add_test(NAME rostbit_game COMMAND ${CMAKE_COMMAND}
        -DCHECK=${matnes_check_tool} -DROM=${rostbit_rom} -DWORK=${CMAKE_CURRENT_BINARY_DIR}/rostbit-game-test
        -P ${CMAKE_CURRENT_SOURCE_DIR}/test/rostbit_game.cmake)
    set_tests_properties(rostbit_game PROPERTIES TIMEOUT 600)
    add_test(NAME graphics_cli COMMAND ${CMAKE_COMMAND}
        -DCHECK=${matnes_check_tool} -DROM=${rostbit_rom} -DRECORDING=${CMAKE_CURRENT_SOURCE_DIR}/test/rostbit-game.mnr
        -DWORK=${CMAKE_CURRENT_BINARY_DIR}/graphics-cli -P ${CMAKE_CURRENT_SOURCE_DIR}/test/graphics_cli.cmake)
    set_tests_properties(graphics_cli PROPERTIES TIMEOUT 600)
    add_test(NAME dbg_cli COMMAND ${CMAKE_COMMAND}
        -DASM=${matnes_asm_tool} -DCHECK=${matnes_check_tool}
        -DSOURCE=${CMAKE_CURRENT_SOURCE_DIR}/examples/tests/debug.asm
        -DWORK=${CMAKE_CURRENT_BINARY_DIR}/dbg-cli
        -P ${CMAKE_CURRENT_SOURCE_DIR}/test/dbg_cli.cmake)
    set_tests_properties(dbg_cli PROPERTIES TIMEOUT 120)
    target_compile_definitions(controller_test PRIVATE
        MATNES_TROM_CONTROLLER="${CMAKE_CURRENT_SOURCE_DIR}/examples/tests/controller.asm")
    if(MATNES_BUILD_GUI)
        add_test(NAME native_cli COMMAND ${CMAKE_COMMAND}
            -DMATNES=$<TARGET_FILE:matnes> -DASM=${matnes_asm_tool} -DCHECK=${matnes_check_tool}
            -DPNG2CHR=${matnes_png2chr_tool} -DTESTS_DIR=${CMAKE_CURRENT_SOURCE_DIR}/examples/tests
            -DSMOKE=${CMAKE_CURRENT_SOURCE_DIR}/web/examples/ram-smoke.nes
            -DCONTROLLER=${CMAKE_CURRENT_SOURCE_DIR}/examples/tests/controller.asm
            -DWORK=${CMAKE_CURRENT_BINARY_DIR}
            -P ${CMAKE_CURRENT_SOURCE_DIR}/test/native_cli.cmake)
        set_tests_properties(native_cli PROPERTIES TIMEOUT 60)
    endif()
    target_compile_definitions(session_state_test PRIVATE
        MATNES_TROM_CONTROLLER="${CMAKE_CURRENT_SOURCE_DIR}/examples/tests/controller.asm")
    add_test(NAME state_cli COMMAND ${CMAKE_COMMAND}
        -DCHECK=${matnes_check_tool} -DASM=${matnes_asm_tool}
        -DSOURCE=${CMAKE_CURRENT_SOURCE_DIR}/examples/tests/controller.asm
        -DSMOKE=${CMAKE_CURRENT_SOURCE_DIR}/web/examples/ram-smoke.nes
        -DWORK=${CMAKE_CURRENT_BINARY_DIR}/state-cli
        -P ${CMAKE_CURRENT_SOURCE_DIR}/test/state_cli.cmake)
    set_tests_properties(state_cli PROPERTIES TIMEOUT 60)
    add_test(NAME replay_cli COMMAND ${CMAKE_COMMAND}
        -DCHECK=${matnes_check_tool} -DASM=${matnes_asm_tool}
        -DSOURCE=${CMAKE_CURRENT_SOURCE_DIR}/examples/tests/controller.asm
        -DSMOKE=${CMAKE_CURRENT_SOURCE_DIR}/web/examples/ram-smoke.nes
        -DDATA=${CMAKE_CURRENT_SOURCE_DIR}/test/data
        -DWORK=${CMAKE_CURRENT_BINARY_DIR}/replay-cli
        -P ${CMAKE_CURRENT_SOURCE_DIR}/test/replay_cli.cmake)
    set_tests_properties(replay_cli PROPERTIES TIMEOUT 90)
    target_compile_definitions(latency_test PRIVATE
        MATNES_TROM_LATENCY="${CMAKE_CURRENT_SOURCE_DIR}/examples/tests/latency.asm")
    target_compile_definitions(presentation_test PRIVATE
        MATNES_TROM_CONTROLLER="${CMAKE_CURRENT_SOURCE_DIR}/examples/tests/controller.asm")
    target_compile_definitions(audio_output_test PRIVATE
        MATNES_TROM_APU="${CMAKE_CURRENT_SOURCE_DIR}/examples/tests/apu.asm")
    target_compile_definitions(apu2a03_test PRIVATE
        MATNES_TROM_APU="${CMAKE_CURRENT_SOURCE_DIR}/examples/tests/apu.asm")
endif()

# Installation (release packages: .deb, .tar.gz, Windows zip; see
# .github/workflows/release.yml and tools/package-linux.sh). Layout:
#   bin/                    matnes, matnes-check, matnes-asm, matnes-png2chr
#   lib/libretro/           matnes_libretro.so (Windows: bin/matnes_libretro.dll)
#   share/matnes/roms/      Rostbit and the TROM programs (listed by --console)
#   share/doc/matnes/       README and docs
#   share/applications/     menu entries; lib/systemd/user/ an opt-in autostart
if(NOT EMSCRIPTEN)
    include(GNUInstallDirs)
    set(matnes_programs matnes-check matnes-asm matnes-png2chr)
    if(TARGET matnes)
        list(APPEND matnes_programs matnes)
    endif()
    if(WIN32)
        # MinGW: the runtime DLLs (SDL2, libstdc++, ANGLE's libGLESv2) go next to
        # the programs. They live beside the compiler (e.g. C:/msys64/mingw64/bin).
        get_filename_component(matnes_toolchain_bin "${CMAKE_CXX_COMPILER}" DIRECTORY)
        install(TARGETS ${matnes_programs} RUNTIME_DEPENDENCY_SET matnes_runtime RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
        install(RUNTIME_DEPENDENCY_SET matnes_runtime
            PRE_EXCLUDE_REGEXES "api-ms-.*" "ext-ms-.*"
            POST_EXCLUDE_REGEXES ".*[Ss][Yy][Ss][Tt][Ee][Mm]32/.*"
            DIRECTORIES "${matnes_toolchain_bin}"
            RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
        # SDL loads ANGLE's EGL at run time (not a link dependency).
        find_file(MATNES_ANGLE_EGL NAMES libEGL.dll PATHS "${matnes_toolchain_bin}" NO_DEFAULT_PATH)
        if(MATNES_ANGLE_EGL)
            install(FILES "${MATNES_ANGLE_EGL}" DESTINATION ${CMAKE_INSTALL_BINDIR})
        endif()
    else()
        install(TARGETS ${matnes_programs} RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
    endif()
    if(TARGET matnes_libretro)
        install(TARGETS matnes_libretro
            LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}/libretro
            RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
    endif()
    install(FILES "${rostbit_rom}" DESTINATION ${CMAKE_INSTALL_DATADIR}/matnes/roms RENAME "Rostbit.nes")
    install(FILES ${bundled_roms} DESTINATION ${CMAKE_INSTALL_DATADIR}/matnes/roms)
    install(FILES README.md LICENSE THIRD_PARTY_NOTICES.md DESTINATION ${CMAKE_INSTALL_DOCDIR})
    install(DIRECTORY docs/ DESTINATION ${CMAKE_INSTALL_DOCDIR}/docs FILES_MATCHING PATTERN "*.md")
    if(UNIX AND NOT APPLE)
        install(FILES packaging/linux/matnes.desktop packaging/linux/matnes-open.desktop
            DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
        install(FILES packaging/linux/matnes-console.service DESTINATION lib/systemd/user)
        install(PROGRAMS packaging/linux/matnes-autostart DESTINATION ${CMAKE_INSTALL_BINDIR})
    endif()
endif()
