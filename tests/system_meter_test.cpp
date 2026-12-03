// The system meter's parsing: /proc/stat's CPU lines and /proc/meminfo, with and without MemAvailable.
#include "app/SystemMeter.h"

#include <cstdio>
#include <cstdlib>

namespace
{
int failures = 0;
#define CHECK(x)                                                                                                       \
    do                                                                                                                 \
    {                                                                                                                  \
        if (! (x))                                                                                                     \
        {                                                                                                              \
            std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #x);                                                    \
            ++failures;                                                                                                \
        }                                                                                                              \
    } while (false)

bool near(float a, float b) { return a - b < 0.001f && b - a < 0.001f; }
} // namespace

int main()
{
    const auto before = app::parseCpuTimes("cpu  100 0 100 700 100 0 0 0 0 0\n"
                                           "cpu0 50 0 50 350 50 0 0 0 0 0\n"
                                           "cpu1 50 0 50 350 50 0 0 0 0 0\n"
                                           "intr 12345 0 0\n");
    CHECK(before.size() == 3);
    CHECK(before[0].total == 1000 && before[0].busy == 200);
    // Core 1 busy 80 of 100 jiffies, core 0 busy 20 of 100.
    const auto after = app::parseCpuTimes("cpu  200 0 100 800 100 0 0 0 0 0\n"
                                          "cpu0 60 0 60 430 50 0 0 0 0 0\n"
                                          "cpu1 130 0 50 370 50 0 0 0 0 0\n");
    const auto u = app::cpuUse(before, after);
    CHECK(near(u.total, 0.5f));
    CHECK(u.busiestCore == 1 && near(u.busiest, 0.8f));
    CHECK(app::cpuUse({}, after).busiestCore == -1); // the first reading gives nothing

    // One CPU: the busiest core is the total.
    const auto one0 = app::parseCpuTimes("cpu 10 0 10 80 0\ncpu0 10 0 10 80 0\n");
    const auto one1 = app::parseCpuTimes("cpu 40 0 10 150 0\ncpu0 40 0 10 150 0\n");
    const auto u1 = app::cpuUse(one0, one1);
    CHECK(u1.busiestCore == 0 && near(u1.busiest, 0.3f) && near(u1.total, 0.3f));

    const auto withAvailable = app::parseRamUse("MemTotal:        1000000 kB\nMemFree:          100000 kB\n"
                                                "MemAvailable:     600000 kB\nBuffers:           20000 kB\n"
                                                "Cached:           400000 kB\n");
    CHECK(withAvailable.totalKb == 1000000 && withAvailable.usedKb == 400000);
    const auto oldKernel = app::parseRamUse("MemTotal:        1000000 kB\nMemFree:          100000 kB\n"
                                            "Buffers:           20000 kB\nCached:           400000 kB\n"
                                            "SwapCached:            0 kB\nSReclaimable:      30000 kB\n");
    CHECK(oldKernel.totalKb == 1000000 && oldKernel.usedKb == 450000);

    if (failures != 0)
        return EXIT_FAILURE;
    std::printf("system meter: all passed\n");
    return EXIT_SUCCESS;
}
