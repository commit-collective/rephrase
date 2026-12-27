# base: types, limits, real-time primitives, threads, time, SIMD, log — and base/os, the only OS boundary (Linux).
file(GLOB BASE_OS_SOURCES CONFIGURE_DEPENDS os/posix/*.cpp os/linux/*.cpp)

app_module(base
    SOURCES
        Log.cpp
        rt/RealtimeContract.cpp
        threads/ThreadMap.cpp
        threads/Spawn.cpp
        threads/LogWriter.cpp
        ${BASE_OS_SOURCES}
    LIBS Threads::Threads ${CMAKE_DL_LIBS})
# glibc < 2.17 (the unit's 2.13): clock_gettime and clock_nanosleep live in librt.
target_link_libraries(app_base PUBLIC rt)
