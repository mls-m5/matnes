cmake_minimum_required(VERSION 3.25)
project(matnes LANGUAGES CXX)

option(MATNES_BUILD_GUI "Build the MatGui desktop frontend" ON)
include(CTest)

add_library(matnes_cpu STATIC src/cpu.cpp)
target_include_directories(matnes_cpu PUBLIC src)
target_compile_features(matnes_cpu PUBLIC cxx_std_20)

if(MATNES_BUILD_GUI)
    find_package(SDL2_image CONFIG REQUIRED)

    function(matnes_add_matgui)
        # Only register matnes tests in this build, not MatGui's own tests.
        set(BUILD_TESTING OFF)
        set(NO_BUILD_TESTING ON)
        add_subdirectory(lib/matgui EXCLUDE_FROM_ALL)
    endfunction()
    matnes_add_matgui()

    add_executable(matnes
        src/main.cpp
        src/ppuview.cpp
        src/apu.cpp
        src/assembler.cpp
    )
    target_link_libraries(matnes PRIVATE matnes_cpu MatGui SDL2_image::SDL2_image)
endif()

if(BUILD_TESTING)
    add_library(matnes_test_main STATIC test/mls-unit-test/test_main.cpp)
    target_compile_features(matnes_test_main PUBLIC cxx_std_20)

    foreach(test_name IN ITEMS cpu_tick cpu_register instruction)
        add_executable(${test_name}_test test/${test_name}_test.cpp)
        target_link_libraries(${test_name}_test PRIVATE matnes_cpu matnes_test_main)
        add_test(NAME ${test_name} COMMAND ${test_name}_test)
    endforeach()
endif()
