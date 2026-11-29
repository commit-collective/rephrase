# engine: the demo synth (hal::AudioCallback on the codecs, hal::TriggerSink for the panel's pads).
app_module(engine
    SOURCES Synth.cpp
    DEPS app::hal app::base)
