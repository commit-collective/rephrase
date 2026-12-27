// The system meter of the top bar: CPU in total and on its busiest core, the RAM in use, the engine's share of each
// audio period and the xruns since start. The CPU and RAM come from /proc, read once a second on the UI thread. The
// audio figures come from the engine's real-time-safe counters. The parsing is plain code the host tests cover.
// The processor's temperature comes from /sys where the kernel has a sensor for it. ThreadMeter gives each thread's
// share of a core for the log, from /proc/self/task.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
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

// The most RAM the app has held since it started (VmHWM), in kB, from /proc/self/status. 0 when the text has none.
std::uint64_t parseHighWaterKb(std::string_view procStatus);

// A thermal zone's temperature in degrees Celsius: the kernel gives thousandths, the i.MX6's old one whole degrees.
// None for a text that is no plausible temperature.
std::optional<float> parseTemperature(std::string_view zoneTemp);

// A thread's name and CPU time (user and system, in clock ticks) from /proc/self/task/<tid>/stat.
struct ThreadTimes
{
    int tid = 0;
    std::string name;
    std::uint64_t ticks = 0;
};
std::optional<ThreadTimes> parseThreadStat(std::string_view stat);

// Each thread's share of one core between two readings `ticks` apart, the busiest first. 1 is a core kept busy. A
// thread seen only in the second reading counts from 0.
struct ThreadUse
{
    int tid = 0;
    std::string name;
    float share = 0;
};
std::vector<ThreadUse> threadUse(const std::vector<ThreadTimes>& before, const std::vector<ThreadTimes>& after,
                                 double ticks);

// The process's threads, read on the UI thread with the minute's SYS line.
class ThreadMeter
{
public:
    // The threads' shares since the last call (nothing the first time), and a line for the log.
    std::vector<ThreadUse> read(double nowMs);
    static std::string describe(const std::vector<ThreadUse>& use);

private:
    std::vector<ThreadTimes> last_;
    double lastMs_ = -1;
    std::vector<char> buffer_;
};

class SystemMeter
{
public:
    struct Reading
    {
        bool valid = false;
        CpuUse cpu;
        RamUse ram;
        std::uint64_t appPeakKb = 0;  // the app's own high-water mark
        std::optional<float> celsius; // none without a sensor
    };
    // Reads /proc again. The first call has no CPU figures yet.
    Reading read();

private:
    std::vector<CpuTimes> last_;
    std::vector<char> buffer_;
};
} // namespace app
