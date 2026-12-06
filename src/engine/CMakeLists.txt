# engine: the audio engine (hal::AudioCallback on the codecs).
app_module(engine
    SOURCES BeatGrid.cpp Engine.cpp Scheduler.cpp Takes.cpp
    DEPS app::hal app::base)
