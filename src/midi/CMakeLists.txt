# midi: the byte-stream parser (Parser.h) and the app's port set (Ports: hot-plug, reader threads, send to all),
# the mapping of the app's actions (MidiMap) and what keeps a device in time with MAIN (SyncOut).
app_module(midi
    SOURCES Ports.cpp MidiMap.cpp SyncOut.cpp
    DEPS app::hal app::base)
