# engine: the audio engine (hal::AudioCallback on the codecs).
app_module(engine
    SOURCES Engine.cpp
    DEPS app::hal app::base)
