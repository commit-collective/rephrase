// The system meter of the top bar: CPU in total and on its busiest core, the RAM in use, the engine's share of each
// audio period and the xruns since start. The CPU and RAM come from /proc, read once a second on the UI thread. The
// audio figures come from the engine's real-time-safe counters. The parsing is plain code the host tests cover.
#pragma once

#include <cstdint>
#include <string_view>
#include <vector>

namespace app
{
// The busy and total jiffies of a CPU line of /proc/stat.
struct CpuTimes
{
    std::uint64_t busy = 0, total = 0;
};

// /proc/stat's "cpu" line first, then each core's. Empty when the text has none.
std::vector<CpuTimes> parseCpuTimes(std::string_view procStat);

// The share of the time busy between two readings, 0 to 1, for the total and for the busiest core.
struct CpuUse
{
    float total = 0, busiest = 0;
    int busiestCore = -1;
};
CpuUse cpuUse(const std::vector<CpuTimes>& before, const std::vector<CpuTimes>& after);

// The RAM in use and in all, in kB, from /proc/meminfo. In use leaves out what the kernel can reclaim: MemAvailable
// when the kernel gives it, else the free memory, the buffers, the page cache and the reclaimable slab.
struct RamUse
{
    std::uint64_t usedKb = 0, totalKb = 0;
};
RamUse parseRamUse(std::string_view procMeminfo);

class SystemMeter
{
public:
    struct Reading
    {
        bool valid = false;
        CpuUse cpu;
        RamUse ram;
    };
    // Reads /proc again. The first call has no CPU figures yet.
    Reading read();

private:
    std::vector<CpuTimes> last_;
    std::vector<char> buffer_;
};
} // namespace app
