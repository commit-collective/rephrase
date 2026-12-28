// Where a take's slices are cut: the markers of its warp, and the steps a groove rearranges, each with its own size.
// What a groove leaves alone plays in the warp's slices. What it changes is cut at the step, and inside a step longer
// than a slice at the slices too, so it stays as tight as the warp. The sound (engine::TakeReader) and its picture
// (gui::home::sliceViewer) both ask here. Places are in the round, in frames or in beats.
#pragma once

#include <algorithm>
#include <cmath>

namespace base
{
// What a step plays: the step whose audio it takes, its start `parts` times over, backward or not
struct StepPlay
{
    int from = 0, parts = 1;
    bool back = false;
    bool changed = false; // the groove changes it
};
template <class T> struct SliceCut
{
    T start = 0, length = 0; // the slice in the round, without its crossfade
    T until = 0;             // how far into it the step it was cut for reaches, its length when the slice ends first
    T top = 0;               // where the audio it plays starts
};
template <class T> struct SliceGrid
{
    T slice, step; // from one marker to the next, and from one step to the next
    T round;
    T close; // how far two places are the same

    T stepSize() const noexcept { return std::min(step, round); }
    int steps() const noexcept { return std::max(static_cast<int>(std::ceil((round - 2 * close) / stepSize())), 1); }
    int stepAt(T at) const noexcept { return std::clamp(whole(at / stepSize(), stepSize()), 0, steps() - 1); }
    T stepTop(int number) const noexcept { return static_cast<T>(number) * stepSize(); }
    T stepEnd(int number) const noexcept { return std::min(stepTop(number + 1), round); }

    // The slice at the place `at`, which is in the step `number`
    SliceCut<T> cut(T at, int number, const StepPlay& play) const noexcept
    {
        const T top = stepTop(number), end = stepEnd(number);
        const T marked = std::min(slice, round);
        if (! play.changed)
        {
            const T start = static_cast<T>(std::max(whole(at / marked, marked), 0)) * marked;
            const T length = std::min(marked, round - start), until = end - start;
            return {start, length, until < length - 2 * close ? until : length, start};
        }
        const T part = (end - top) / static_cast<T>(play.parts), each = std::min(part, marked);
        const T partTop = top + static_cast<T>(std::clamp(whole((at - top) / part, part), 0, play.parts - 1)) * part;
        const int last = std::max(static_cast<int>(std::ceil((part - close) / each)) - 1, 0);
        const T into = static_cast<T>(std::clamp(whole((at - partTop) / each, each), 0, last)) * each;
        const T length = std::min(each, part - into);
        return {partTop + into, length, length, stepTop(play.from) + (play.back ? part - into - length : into)};
    }

private:
    // `n` sizes, a place just before one counted as on it
    int whole(T n, T size) const noexcept { return static_cast<int>(std::floor(n + close / size)); }
};
} // namespace base
