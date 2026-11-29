# midi: the byte-stream parser (Parser.h) and the app's port set (Ports: hot-plug, reader threads, send to all).
app_module(midi
    SOURCES Ports.cpp
    DEPS app::engine app::hal app::base)
