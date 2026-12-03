#include "app/SystemMeter.h"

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
    text = nl == std::string_view::npos ? std::string_view {} : text.substr(nl + 1);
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
        if (r.ec != std::errc {})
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
    return r;
}
} // namespace app
