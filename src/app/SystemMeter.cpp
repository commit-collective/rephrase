#include "app/SystemMeter.h"

#include "base/os/File.h"
#include "base/os/Process.h"

#include <algorithm>
#include <charconv>
#include <cstdio>

namespace app
{
namespace
{
std::string_view nextLine(std::string_view& text) noexcept
{
    const auto nl = text.find('\n');
    const auto line = text.substr(0, nl);
    text = nl == std::string_view::npos ? std::string_view{} : text.substr(nl + 1);
    return line;
}

// The numbers of a line after its first word.
std::vector<std::uint64_t> numbers(std::string_view line)
{
    std::vector<std::uint64_t> out;
    const char* p = line.data();
    const char* end = p + line.size();
    while (p < end && *p != ' ')
        ++p;
    while (p < end)
    {
        while (p < end && *p == ' ')
            ++p;
        std::uint64_t v = 0;
        const auto r = std::from_chars(p, end, v);
        if (r.ec != std::errc{})
            break;
        out.push_back(v);
        p = r.ptr;
    }
    return out;
}

float share(std::uint64_t busy, std::uint64_t total) noexcept
{
    return total == 0 ? 0.0f : std::clamp(static_cast<float>(busy) / static_cast<float>(total), 0.0f, 1.0f);
}

bool readFile(const char* path, std::vector<char>& buffer, std::string_view& text)
{
    std::FILE* f = std::fopen(path, "r");
    if (f == nullptr)
        return false;
    buffer.resize(16384);
    const auto n = std::fread(buffer.data(), 1, buffer.size(), f);
    std::fclose(f);
    text = std::string_view(buffer.data(), n);
    return n > 0;
}
} // namespace

std::vector<CpuTimes> parseCpuTimes(std::string_view procStat)
{
    std::vector<CpuTimes> out;
    while (! procStat.empty())
    {
        const auto line = nextLine(procStat);
        if (! line.starts_with("cpu"))
            continue;
        // user nice system idle iowait irq softirq steal: idle and iowait are the idle time.
        const auto v = numbers(line);
        if (v.size() < 4)
            continue;
        CpuTimes t;
        for (std::size_t i = 0; i < std::min<std::size_t>(v.size(), 8); ++i)
            t.total += v[i];
        const auto idle = v[3] + (v.size() > 4 ? v[4] : 0);
        t.busy = t.total - idle;
        out.push_back(t);
    }
    return out;
}

CpuUse cpuUse(const std::vector<CpuTimes>& before, const std::vector<CpuTimes>& after)
{
    CpuUse u;
    if (before.empty() || before.size() != after.size())
        return u;
    const auto delta = [&](std::size_t i, float& out)
    {
        if (after[i].total < before[i].total || after[i].busy < before[i].busy)
            return false;
        out = share(after[i].busy - before[i].busy, after[i].total - before[i].total);
        return true;
    };
    delta(0, u.total);
    for (std::size_t i = 1; i < after.size(); ++i)
    {
        float s = 0;
        if (delta(i, s) && (u.busiestCore < 0 || s > u.busiest))
        {
            u.busiest = s;
            u.busiestCore = static_cast<int>(i - 1);
        }
    }
    if (u.busiestCore < 0) // a single CPU: its line is the total
    {
        u.busiest = u.total;
        u.busiestCore = 0;
    }
    return u;
}

std::uint64_t parseHighWaterKb(std::string_view procStatus)
{
    while (! procStatus.empty())
    {
        const auto line = nextLine(procStatus);
        if (line.starts_with("VmHWM:"))
        {
            const auto v = numbers(line);
            return v.empty() ? 0 : v[0];
        }
    }
    return 0;
}

RamUse parseRamUse(std::string_view procMeminfo)
{
    std::uint64_t total = 0, available = 0, freeKb = 0, buffers = 0, cached = 0, reclaimable = 0;
    bool hasAvailable = false;
    while (! procMeminfo.empty())
    {
        const auto line = nextLine(procMeminfo);
        const auto v = numbers(line);
        if (v.empty())
            continue;
        if (line.starts_with("MemTotal:"))
            total = v[0];
        else if (line.starts_with("MemAvailable:"))
            available = v[0], hasAvailable = true;
        else if (line.starts_with("MemFree:"))
            freeKb = v[0];
        else if (line.starts_with("Buffers:"))
            buffers = v[0];
        else if (line.starts_with("Cached:"))
            cached = v[0];
        else if (line.starts_with("SReclaimable:"))
            reclaimable = v[0];
    }
    if (! hasAvailable)
        available = freeKb + buffers + cached + reclaimable;
    return {total > available ? total - available : 0, total};
}

std::optional<ThreadTimes> parseThreadStat(std::string_view stat)
{
    // "<tid> (<name>) <state> ..." with utime and stime the 14th and 15th fields. The name may hold spaces and
    // parentheses, so it ends at the last ')'.
    const auto open = stat.find('('), close = stat.rfind(')');
    if (open == std::string_view::npos || close == std::string_view::npos || close < open)
        return std::nullopt;
    ThreadTimes t;
    // NOLINTNEXTLINE(bugprone-suspicious-stringview-data-usage): from_chars reads a range, not a C string
    if (std::from_chars(stat.data(), stat.data() + open, t.tid).ec != std::errc{})
        return std::nullopt;
    t.name = std::string(stat.substr(open + 1, close - open - 1));
    const char* p = stat.data() + close + 1;
    const char* end = stat.data() + stat.size();
    std::uint64_t utime = 0, stime = 0;
    for (int field = 3; field <= 15; ++field)
    {
        while (p < end && *p == ' ')
            ++p;
        const char* start = p;
        while (p < end && *p != ' ')
            ++p;
        if (start == p)
            return std::nullopt;
        if (field == 14 && std::from_chars(start, p, utime).ec != std::errc{})
            return std::nullopt;
        if (field == 15 && std::from_chars(start, p, stime).ec != std::errc{})
            return std::nullopt;
    }
    t.ticks = utime + stime;
    return t;
}

std::vector<ThreadUse> threadUse(const std::vector<ThreadTimes>& before, const std::vector<ThreadTimes>& after,
                                 double ticks)
{
    std::vector<ThreadUse> out;
    if (ticks <= 0)
        return out;
    for (const auto& a : after)
    {
        std::uint64_t from = 0;
        for (const auto& b : before)
            if (b.tid == a.tid)
                from = b.ticks;
        const auto used = a.ticks > from ? a.ticks - from : 0;
        out.push_back({a.tid, a.name, static_cast<float>(static_cast<double>(used) / ticks)});
    }
    std::stable_sort(out.begin(), out.end(), [](const ThreadUse& x, const ThreadUse& y) { return x.share > y.share; });
    return out;
}

std::optional<float> parseTemperature(std::string_view zoneTemp)
{
    int raw = 0;
    if (std::from_chars(zoneTemp.data(), zoneTemp.data() + zoneTemp.size(), raw).ec != std::errc{})
        return std::nullopt;
    const float c = raw >= 1000 ? static_cast<float>(raw) / 1000.0f : static_cast<float>(raw);
    if (c < 1 || c > 150)
        return std::nullopt;
    return c;
}

std::vector<ThreadUse> ThreadMeter::read(double nowMs)
{
    std::vector<ThreadTimes> now;
    for (const std::string& task : base::os::folderEntries("/proc/self/task"))
    {
        if (task[0] < '0' || task[0] > '9')
            continue;
        char path[300];
        std::snprintf(path, sizeof path, "/proc/self/task/%s/stat", task.c_str());
        std::string_view text;
        if (readFile(path, buffer_, text))
            if (auto t = parseThreadStat(text))
                now.push_back(std::move(*t));
    }
    std::vector<ThreadUse> use;
    if (lastMs_ >= 0)
        use = threadUse(last_, now, (nowMs - lastMs_) / 1000.0 * static_cast<double>(base::os::cpuTicksPerSecond()));
    last_ = std::move(now);
    lastMs_ = nowMs;
    return use;
}

std::string ThreadMeter::describe(const std::vector<ThreadUse>& use)
{
    std::string s;
    for (const auto& u : use)
    {
        char part[64];
        std::snprintf(part, sizeof part, "%s%s[%d]=%.1f%%", s.empty() ? "" : " ", u.name.c_str(), u.tid,
                      static_cast<double>(u.share * 100));
        s += part;
    }
    return s;
}

SystemMeter::Reading SystemMeter::read()
{
    Reading r;
    std::string_view text;
    if (readFile("/proc/stat", buffer_, text))
    {
        auto now = parseCpuTimes(text);
        r.cpu = cpuUse(last_, now);
        r.valid = ! last_.empty() && ! now.empty();
        last_ = std::move(now);
    }
    if (readFile("/proc/meminfo", buffer_, text))
        r.ram = parseRamUse(text);
    if (readFile("/proc/self/status", buffer_, text))
        r.appPeakKb = parseHighWaterKb(text);
    if (readFile("/sys/class/thermal/thermal_zone0/temp", buffer_, text))
        r.celsius = parseTemperature(text);
    return r;
}
} // namespace app
