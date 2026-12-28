// The waveform of something that goes round: each column of what was heard, at the beat of the round it was heard. What
// lies ahead of the beat now is from the round before. MAIN's 16 beats on the LOOP page, and a take behind its effects
// on the FX page. Plain code, tested on the host (tests/loop_pads_test.cpp).
#pragma once

#include "base/WaveColumn.h"

#include <array>
#include <cmath>
#include <cstddef>

namespace app
{
template <std::size_t Bins> class RoundWave
{
public:
    void push(const base::WaveColumn& c) noexcept // what was heard since the last place(), in order
    {
        if (count_ < columns_.size())
            columns_[count_++] = c;
        else
            columns_.back().add(c);
    }
    // They end at this beat of a round of `round` beats. `hold`: something else is heard, and the picture stays as it
    // is.
    void place(float beat, float round, bool hold) noexcept
    {
        if (count_ == 0 && ! hold)
            return;
        float passed = beat - beat_;
        if (passed < 0)
            passed += round;
        if (! hold && passed < kJumpBeats) // more is a jump: they were somewhere else
            for (std::size_t i = 0; i < count_; ++i)
            {
                const auto end = [&](std::size_t k)
                { return beat_ + passed * static_cast<float>(k) / static_cast<float>(count_); };
                write(end(i), end(i + 1), static_cast<float>(Bins) / round, columns_[i]);
            }
        beat_ = beat;
        count_ = 0;
    }
    // Another sound, which is at this beat now
    void clear(float beat) noexcept
    {
        bins_ = {};
        count_ = 0;
        last_ = kNone;
        beat_ = beat;
    }
    const std::array<base::WaveColumn, Bins>& bins() const noexcept { return bins_; }

private:
    static constexpr float kJumpBeats = 2;
    static constexpr std::size_t kNone = Bins;

    // Every bin from one beat to the other, as a short round has more bins than columns. The one the column before it
    // ended in is its own only when it goes no further.
    void write(float from, float to, float perBeat, const base::WaveColumn& c) noexcept
    {
        const auto end = static_cast<std::size_t>(to * perBeat);
        auto bin = static_cast<std::size_t>(from * perBeat);
        if (bin % Bins == last_ && bin < end)
            ++bin;
        for (; bin <= end; ++bin)
        {
            auto& at = bins_[bin % Bins];
            if (bin % Bins != last_)
                at = {};
            at.add(c);
            last_ = bin % Bins;
        }
    }

    std::array<base::WaveColumn, Bins> bins_{};
    std::array<base::WaveColumn, 64> columns_{};
    std::size_t count_ = 0;
    float beat_ = 0;
    std::size_t last_ = kNone; // the last bin written
};
} // namespace app
