# link: Pro DJ Link. The packets and the players' state are plain code (tests/link_test.cpp), the link thread owns
# the sockets.
app_module(link
    SOURCES Link.cpp LoopTracker.cpp Packets.cpp Players.cpp
    DEPS app::base)
