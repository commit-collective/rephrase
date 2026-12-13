// How the audio periods' loads spread, for the log: the share of the period each one took, counted in steps of 1%.
// One writer (the audio thread) adds a load to its step, wait-free and without allocating. One reader (the UI thread)
// takes the spread since its last reading: the 99th percentile and how many periods took longer than the period.
// The counts wrap, so the reader works on differences.
#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

namespace base::rt
{
class LoadHistogram
{
public:
    static constexpr int kSteps = 200; // 0% to 200% of the period, the last step holds everything longer

    // [rt] One period's load, 1 being the whole period.
    void add(float load) noexcept
    {
        auto& c = counts_[step(load)];
        c.store(c.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed);
    }

    struct Spread
    {
        std::uint32_t periods = 0; // since the last reading
        std::uint32_t late = 0;    // of those, the ones that took longer than the period
        float p99 = 0;             // the load 99% of them stayed under, to the step above
        bool beyond = false;       // p99 is in the last step, open-ended: the load was at least p99, maybe more
    };
    // [UI] The spread since the last call.
    Spread take() noexcept
    {
        std::array<std::uint32_t, kSteps> now{};
        Spread s;
        for (std::size_t i = 0; i < now.size(); ++i)
        {
            const auto v = counts_[i].load(std::memory_order_relaxed);
            now[i] = v - seen_[i];
            seen_[i] = v;
            s.periods += now[i];
            if (i >= 100)
                s.late += now[i];
        }
        const std::uint32_t under = s.periods - s.periods / 100; // the periods the 99th percentile covers
        std::uint32_t sum = 0;
        for (std::size_t i = 0; i < now.size() && s.periods > 0; ++i)
        {
            sum += now[i];
            if (sum >= under)
            {
                s.beyond = i + 1 == now.size();
                s.p99 = static_cast<float>(s.beyond ? i : i + 1) / 100.0f;
                break;
            }
        }
        return s;
    }

private:
    static std::size_t step(float load) noexcept
    {
        if (! (load > 0.0f))
            return 0;
        const float i = load * 100.0f;
        return i >= static_cast<float>(kSteps - 1) ? kSteps - 1 : static_cast<std::size_t>(i);
    }

    std::array<std::atomic<std::uint32_t>, kSteps> counts_{};
    std::array<std::uint32_t, kSteps> seen_{}; // the reader's
};
} // namespace base::rt
