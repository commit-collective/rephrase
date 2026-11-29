# Compiler flags and the module helper (freesp16 v2 cmake/Flags.cmake).
#
# app_module(<name> [SOURCES ...] [DEPS ...] [LIBS ...])
#   A static library app_<name> (alias app::<name>) with src/ on the include path. DEPS are other app::<module>
#   targets: the layers of src/ (see README.md, "Architecture").

set(APP_WARNINGS -Wall -Wextra -Wpedantic -Wshadow -Wnon-virtual-dtor -Wcast-align -Wunused -Woverloaded-virtual
                 -Wnull-dereference -Wdouble-promotion -Wformat=2 -Wimplicit-fallthrough)
if(APP_WERROR)
    list(APPEND APP_WARNINGS -Werror)
endif()

# No contraction into fused multiply-add, so a kernel gives the same bits however it is compiled.
set(APP_FP_FLAGS -ffp-contract=off -fno-math-errno)
# The unit's Cortex-A9 (toolchain/cross.cmake sets the same for the C library objects).
set(APP_ARCH_FLAGS -march=armv7-a -mtune=cortex-a9 -mfpu=neon -mfloat-abi=softfp -mthumb)

function(app_target_defaults target)
    target_compile_options(${target} PRIVATE ${APP_WARNINGS} ${APP_FP_FLAGS} ${APP_ARCH_FLAGS}
                                             -ffunction-sections -fdata-sections)
    target_compile_definitions(${target} PRIVATE APP_RT_CHECKS=$<BOOL:${APP_RT_CHECKS}> APP_NAME="${APP_NAME}")
endfunction()

function(app_module name)
    cmake_parse_arguments(M "" "" "SOURCES;DEPS;LIBS" ${ARGN})
    add_library(app_${name} STATIC ${M_SOURCES})
    add_library(app::${name} ALIAS app_${name})
    target_include_directories(app_${name} PUBLIC ${PROJECT_SOURCE_DIR}/src)
    target_link_libraries(app_${name} PUBLIC ${M_DEPS} ${M_LIBS})
    app_target_defaults(app_${name})
endfunction()

if(CMAKE_BUILD_TYPE STREQUAL "Release")
    add_link_options(-Wl,--gc-sections)
endif()
