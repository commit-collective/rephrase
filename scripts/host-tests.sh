#!/bin/sh
# The host tests: the plain code that needs no unit (the Pro DJ Link packets and players), built with the computer's own
# C++ compiler and run. CXX names another compiler.
set -eu
cd "$(dirname "$0")/.."
out=build/host-tests
mkdir -p "$out"
${CXX:-c++} -std=c++20 -O1 -g -Wall -Wextra -Wpedantic -Wshadow -Werror -fsanitize=address,undefined -Isrc \
    tests/link_test.cpp src/link/Packets.cpp src/link/LoopTracker.cpp src/link/Players.cpp -o "$out/link_test"
"$out/link_test"
