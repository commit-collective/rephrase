// MAIN's waveform over the 16 beats its loop is in: each column of what it played, at the beat it was heard. What lies
// ahead of the beat now is from the round before. Plain code, tested on the host (tests/loop_pads_test.cpp).
#pragma once

#include "base/WaveColumn.h"
#include "engine/Looper.h"
#include "gui/screens/home/HomeView.h"

#include <array>
#include <cmath>
#include <cstddef>

namespace app
{
class LoopWave
{
public:
    using Bins = std::array<base::WaveColumn, gui::home::kLoopWave>;

    void push(const base::WaveColumn& c) noexcept // what was heard since the last place(), in order
    {
        if (count_ < columns_.size())
            columns_[count_++] = c;
        else
            columns_.back().add(c);
    }
    // They end at this beat. `hold`: a loop is what is heard, and the picture stays as it is.
    void place(float beat, bool hold) noexcept
    {
        constexpr float kPerBeat = static_cast<float>(gui::home::kLoopWave) / engine::kLoopRoundBeats;
        if (count_ == 0 && ! hold)
            return;
        float passed = beat - beat_;
        if (passed < 0)
            passed += engine::kLoopRoundBeats;
        if (! hold && passed < kJumpBeats) // more is a jump: they were somewhere else
            for (std::size_t i = 0; i < count_; ++i)
                write(beat_ + passed * static_cast<float>(i + 1) / static_cast<float>(count_), kPerBeat, columns_[i]);
        beat_ = beat;
        count_ = 0;
    }
    const Bins& bins() const noexcept { return bins_; }

private:
    static constexpr float kJumpBeats = 2;

    void write(float beat, float perBeat, const base::WaveColumn& c) noexcept
    {
        const int bin = static_cast<int>(beat * perBeat) % gui::home::kLoopWave;
        auto& at = bins_[static_cast<std::size_t>(bin)];
        if (bin != bin_)
            at = {};
        at.add(c);
        bin_ = bin;
    }

    Bins bins_{};
    std::array<base::WaveColumn, 64> columns_{};
    std::size_t count_ = 0;
    float beat_ = 0;
    int bin_ = -1; // the last one written
};
} // namespace app
