#!/bin/sh
# The takes' benchmark (tests/bench/takes_bench.cpp), built optimised with the computer's own C++ compiler and run.
# CXX names another compiler. Arguments go to the benchmark.
set -eu
cd "$(dirname "$0")/.."
out=build/bench
mkdir -p "$out"
${CXX:-c++} -std=c++20 -O3 -DNDEBUG -ffp-contract=off -fno-math-errno -Wall -Wextra -Wshadow -Werror -Isrc \
    tests/bench/takes_bench.cpp src/engine/BeatGrid.cpp src/engine/Effects.cpp src/engine/Scheduler.cpp \
    src/engine/Takes.cpp \
    -o "$out/takes_bench"
"$out/takes_bench" "$@"
