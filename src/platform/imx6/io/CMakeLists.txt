# platform/imx6/io: the unit's device-independent pieces — the panel, touch and strip codecs, the lamp schedule, the
# SPI link threads over a file descriptor, the unit's MIDI helpers, the codec port map.
app_module(platform_imx6_io
    SOURCES
        CdcStrip.cpp
        CodecMap.cpp
        IrqPlan.cpp
        LampSchedule.cpp
        PanelCodec.cpp
        PanelLink.cpp
        SpiDevice.cpp
        TouchCalibrationFile.cpp
        TouchDecoder.cpp
        UnitMidi.cpp
    DEPS app::hal app::base)
