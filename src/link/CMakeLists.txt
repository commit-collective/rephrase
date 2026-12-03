# link: Pro DJ Link. The packets, the players' state and the network set-up are plain code (tests/link_test.cpp,
# tests/net_test.cpp), the link thread owns the sockets.
app_module(link
    SOURCES Link.cpp LoopTracker.cpp NetSetup.cpp Packets.cpp Players.cpp
    DEPS app::base)
