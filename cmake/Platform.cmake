# The one target: the TORAIZ SP-16's i.MX6 board (ARMv7-A Cortex-A9, armel/softfp with NEON, glibc 2.13). Configure
# with the unit's toolchain (toolchain/cross.cmake, preset unit-armel, scripts/build-unit.sh).
if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux" OR NOT CMAKE_SYSTEM_PROCESSOR MATCHES "^arm")
    message(FATAL_ERROR "The template builds for the SP-16 (i.MX6, armel) only: use scripts/build-unit.sh, or "
                        "cmake --preset unit-armel inside the toolchain container (got ${CMAKE_SYSTEM_NAME} "
                        "${CMAKE_SYSTEM_PROCESSOR})")
endif()
message(STATUS "${APP_NAME}: SP-16 (i.MX6, armel)")
