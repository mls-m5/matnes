# PI1: cross-compile for 64-bit Raspberry Pi OS (bookworm) or any aarch64 Linux
# from an x86 Debian/Ubuntu machine:
#   sudo apt install g++-aarch64-linux-gnu qemu-user-static
#   cmake -S . -B build/pi -DCMAKE_TOOLCHAIN_FILE=cmake/toolchains/aarch64-linux-gnu.cmake \
#         -DMATNES_BUILD_GUI=OFF
#   cmake --build build/pi --parallel
#   ctest --test-dir build/pi -j4      # runs under qemu (binfmt) on x86
# With MATNES_STATIC=ON (CI) the programs need no aarch64 libraries at run time.
set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR aarch64)
set(CMAKE_C_COMPILER aarch64-linux-gnu-gcc)
set(CMAKE_CXX_COMPILER aarch64-linux-gnu-g++)
set(CMAKE_FIND_ROOT_PATH /usr/aarch64-linux-gnu /usr/lib/aarch64-linux-gnu)
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
# Test executables run through qemu when it is installed; CMake scripts that
# start the tools rely on binfmt (qemu-user-static registers it).
find_program(MATNES_QEMU_AARCH64 NAMES qemu-aarch64-static qemu-aarch64)
if(MATNES_QEMU_AARCH64)
    set(CMAKE_CROSSCOMPILING_EMULATOR "${MATNES_QEMU_AARCH64};-L;/usr/aarch64-linux-gnu")
endif()
