// The system meter's parsing: /proc/stat's CPU lines, /proc/meminfo with and without MemAvailable, and a
// thread's stat.
#include "app/SystemMeter.h"
#include "base/rt/LoadHistogram.h"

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

bool near(float a, float b)
{
    return a - b < 0.001f && b - a < 0.001f;
}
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

    // A thread's stat: its name may hold spaces and parentheses. utime 300, stime 50.
    const auto audio = app::parseThreadStat("812 (audio) S 1 812 812 0 -1 4194624 10 0 0 0 300 50 0 0 -51 0 9 0\n");
    CHECK(audio && audio->tid == 812 && audio->name == "audio" && audio->ticks == 350);
    const auto odd = app::parseThreadStat("9 (a (b) c) R 1 9 9 0 -1 0 0 0 0 0 7 3 0 0 20 0 1 0\n");
    CHECK(odd && odd->name == "a (b) c" && odd->ticks == 10);
    CHECK(! app::parseThreadStat("garbage"));
    CHECK(! app::parseThreadStat("5 (short) S 1 2"));
    const std::vector<app::ThreadTimes> t0{{1, "app-main", 1000}, {2, "audio", 500}};
    const std::vector<app::ThreadTimes> t1{{1, "app-main", 1300}, {2, "audio", 6500}, {3, "link", 60}};
    const auto use = app::threadUse(t0, t1, 6000.0); // a minute at 100 ticks a second
    CHECK(use.size() == 3 && use[0].name == "audio" && near(use[0].share, 1.0f));
    CHECK(use[1].name == "app-main" && near(use[1].share, 0.05f) && use[2].tid == 3 && near(use[2].share, 0.01f));
    CHECK(app::ThreadMeter::describe(use) == "audio[2]=100.0% app-main[1]=5.0% link[3]=1.0%");

    CHECK(app::parseHighWaterKb("Name:\tapp\nVmPeak:\t  400000 kB\nVmHWM:\t  312345 kB\nVmRSS:\t  300000 kB\n") ==
          312345);
    CHECK(app::parseHighWaterKb("Name:\tapp\n") == 0);

    CHECK(app::parseTemperature("47\n") == 47.0f);
    CHECK(near(app::parseTemperature("47250\n").value_or(0), 47.25f));
    CHECK(! app::parseTemperature("") && ! app::parseTemperature("off\n") && ! app::parseTemperature("-1\n") &&
          ! app::parseTemperature("0\n") && ! app::parseTemperature("900\n"));

    // The log's load spread: 990 periods at 30%, 8 at 95%, 2 late. The 99th percentile is the 990th period's step.
    base::rt::LoadHistogram loads;
    CHECK(loads.take().periods == 0 && loads.take().p99 == 0.0f);
    for (int i = 0; i < 990; ++i)
        loads.add(0.3f);
    for (int i = 0; i < 8; ++i)
        loads.add(0.95f);
    loads.add(1.2f);
    loads.add(7.0f); // past the last step
    auto spread = loads.take();
    CHECK(spread.periods == 1000 && spread.late == 2 && near(spread.p99, 0.31f) && ! spread.beyond);
    for (int i = 0; i < 100; ++i) // the next reading only sees what came after
        loads.add(i < 98 ? 0.1f : 2.5f);
    spread = loads.take();
    CHECK(spread.periods == 100 && spread.late == 2 && near(spread.p99, 1.99f) && spread.beyond);
    loads.add(-1.0f); // a clock that went back counts as nothing
    CHECK(loads.take().p99 == 0.01f);

    if (failures != 0)
        return EXIT_FAILURE;
    std::printf("system meter: all passed\n");
    return EXIT_SUCCESS;
}
