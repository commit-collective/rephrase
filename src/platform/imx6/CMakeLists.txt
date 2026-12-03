# platform/imx6: the TORAIZ SP-16's i.MX6 board, the only platform (hal::createPlatform). io/ holds the
# device-independent codecs and links (panel, touch, strip, lamps, SPI); this target adds the ALSA, frame-buffer,
# Vivante EGL and /proc pieces of the unit itself. ALSA is linked; EGL / GLES2 are loaded at run time (dlopen), so
# the program starts on a unit whatever its GPU driver state.
pkg_check_modules(ALSA REQUIRED IMPORTED_TARGET alsa)

add_subdirectory(io)

app_module(platform
    SOURCES
        Imx6Platform.cpp
        audio/AnalogLoop.cpp
        audio/CodecGroup.cpp
        audio/Imx6AudioSystem.cpp
        audio/Output2.cpp
        display/EglSurface.cpp
        display/Imx6Display.cpp
        midi/Imx6MidiSystem.cpp
        midi/RawMidi.cpp
        system/Imx6Power.cpp
        system/Imx6Storage.cpp
        system/Imx6Tuning.cpp
        system/Uevent.cpp
    DEPS app::platform_imx6_io app::hal app::base
    LIBS PkgConfig::ALSA)
