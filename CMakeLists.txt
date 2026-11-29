cmake_minimum_required(VERSION 3.25)

# ---- Your app's identity: change these four lines ------------------------------------------------------------------
# NAME: the executable, the boot menu's app id, the data folder on the stick (<NAME>-data) and the settings prefix
# (<NAME>_<KEY> in upper case, '-' → '_'). DISPLAY_NAME (≤ 47 bytes), ID (≤ 39) and VERSION (≤ 23) are what the boot
# menu shows, read from the binary.
set(APP_NAME "app-template")
set(APP_DISPLAY_NAME "App Template")
set(APP_ID "org.freesp16.app-template")
set(APP_VERSION "2.0.0")

# The SP-16 app template, on the freesp16 v2 architecture: one target, the TORAIZ SP-16's i.MX6 board (armel,
# glibc 2.13), built in the toolchain container (toolchain/cross.cmake, scripts/build-unit.sh).
project(${APP_NAME} VERSION ${APP_VERSION} LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF) # plain ISO C++; also keeps the GNU `linux` macro undefined
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

option(APP_RT_CHECKS "Abort on allocation from a real-time thread (debug allocator hook)" OFF)
option(APP_WERROR "Treat warnings as errors" ON)

include(cmake/Platform.cmake)     # checks that this is the unit's toolchain
include(cmake/Flags.cmake)        # app_target_defaults(), app_module()
include(cmake/Deliverables.cmake) # app_deliverable(): the stripped program in out/

add_subdirectory(src)
