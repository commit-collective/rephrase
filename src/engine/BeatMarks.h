// Where each beat of a recording is: the tempo may change within it, so one pace does not place them all.
#pragma once
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace engine
{
class BeatMarks
{
public:
    // A place in the recording, and how many frames a beat takes there
    struct Place
    {
        double frame = 0, framesPerBeat = 0;
    };

    void clear() noexcept { marks_ = {}; }
    // Beat `beat` is at `place`. The first one said stays.
    void mark(std::int64_t beat, const Place& place) noexcept
    {
        if (Mark& m = marks_[index(beat)]; ! m.is(beat))
            m = {true, beat, place};
    }
    // Where `beat`, a place between two too, is. Past the marks, at the nearest one's pace. `other` counts from beat
    // `from`, for when neither beat around it is marked.
    Place at(double beat, const Place& other, double from) const noexcept
    {
        const double whole = std::floor(beat), into = beat - whole;
        const auto b = static_cast<std::int64_t>(whole);
        const Mark &before = marks_[index(b)], &after = marks_[index(b + 1)];
        const Place &here = before.place, &next = after.place;
        if (before.is(b) && after.is(b + 1))
        {
            const double pace = next.frame - here.frame;
            const bool steady = std::fabs(pace - here.framesPerBeat) < kSteady * pace;
            return {here.frame + into * pace, steady ? here.framesPerBeat : pace};
        }
        if (before.is(b))
            return {here.frame + into * here.framesPerBeat, here.framesPerBeat};
        if (after.is(b + 1))
            return {next.frame - (1 - into) * next.framesPerBeat, next.framesPerBeat};
        return {other.frame + (beat - from) * other.framesPerBeat, other.framesPerBeat};
    }

private:
    static constexpr std::size_t kMarks = 64; // more than any loop can reach back over
    static constexpr double kSteady = 1e-3;   // the clock's own jitter is no change of tempo
    struct Mark
    {
        bool there = false;
        std::int64_t beat = 0;
        Place place;
        bool is(std::int64_t b) const noexcept { return there && beat == b; }
    };
    static std::size_t index(std::int64_t beat) noexcept { return static_cast<std::uint64_t>(beat) % kMarks; }
    std::array<Mark, kMarks> marks_{};
};
} // namespace engine
