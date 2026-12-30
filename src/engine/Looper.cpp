#include "engine/Looper.h"

#include <algorithm>
#include <cmath>

namespace engine
{
namespace
{
constexpr double kBegun = -1e18;     // units
constexpr double kDriftFrames = 220; // off the master's beat by more than this, the loop jumps back on it
constexpr double kJumpUnits = 0.8;   // the master's beats jumped: what was recorded no longer lies on them
constexpr double kSameRate = 2e-4;   // a tempo this close to the recording's plays it as it is, frame for frame

constexpr double kOnBeat = 0.1; // units: a change this close after a beat came with it
constexpr double kBefore = 512; // frames kept before the round of a loop, more than its fade and its drift read

double beatsOf(double units) noexcept
{
    return units / kLoopUnitsPerBeat;
}

double wrap(double x, double length) noexcept
{
    return x - length * std::floor(x / length);
}

float cubic(float a, float b, float c, float d, float t) noexcept
{
    const float slopeB = 0.5f * (c - a), slopeC = 0.5f * (d - b), rise = b - c;
    const float bend = slopeB + rise, curve = bend + rise + slopeC;
    return ((curve * t - (bend + curve)) * t + slopeB) * t + b;
}
} // namespace

void Looper::attach(float* a, float* b, std::size_t frames) noexcept
{
    *this = {};
    storage_ = {a, b};
    frames_ = frames;
    ring_.attach(a, frames);
}

// The held recording has all of a loop, and it ended before the loop was taken
bool Looper::fits(std::int64_t start, int length) const noexcept
{
    return placeOf(static_cast<double>(start)).frame > static_cast<double>(held_.oldest()) - 1 &&
           start + length <= heldEnd_;
}

BeatMarks::Place Looper::placeOf(double unit) const noexcept
{
    return heldMarks_.at(beatsOf(unit), anchor_, beatsOf(anchorUnit_));
}

// The beat nearest to now
std::int64_t Looper::beatHere() const noexcept
{
    return static_cast<std::int64_t>(std::llround(unit_ / kLoopUnitsPerBeat)) * kLoopUnitsPerBeat;
}

std::int64_t Looper::inRound(std::int64_t unit) const noexcept
{
    const std::int64_t at = (unit - origin_) % kLoopRoundUnits;
    return at < 0 ? at + kLoopRoundUnits : at;
}

void Looper::wait(std::int64_t start, int length) noexcept
{
    start_ = turn_ = start;
    length_ = length;
    waits_ = true;
    next_ = {};
}

void Looper::begin() noexcept
{
    if (length_ == 0) // a loop keeps its place
        origin_ =
            static_cast<std::int64_t>(std::floor(static_cast<double>(beatHere()) / kLoopBarUnits)) * kLoopBarUnits;
}

void Looper::set(const LoopSpec& to) noexcept
{
    if (! to.valid())
        return;
    if (! to.on())
    {
        length_ = 0;
        waits_ = false;
        next_ = {};
        return;
    }
    if (length_ > 0 && ! waits_)
    {
        next_ = to == LoopSpec{length_, static_cast<int>(inRound(start_))} ? LoopSpec{} : to;
        change();
        return;
    }
    const auto here = static_cast<std::int64_t>(std::floor(unit_ + kRounding));
    wait(here - inRound(here) + to.start, to.length);
}

void Looper::hold(int length) noexcept
{
    // A beat more for where it starts, and one for the fade and the frames until it is taken
    while (length > kLoopBarUnits && length + 2 * kLoopUnitsPerBeat > static_cast<double>(frames_) * perFrame_)
        length /= 2;
    const auto beat = [](double units) { return static_cast<std::int64_t>(units) * kLoopUnitsPerBeat; };
    const std::int64_t here = beat(std::floor((unit_ + kRounding) / kLoopUnitsPerBeat));
    std::int64_t start = std::max(here - length, beat(std::ceil((settled_ - kOnBeat) / kLoopUnitsPerBeat)));
    while (! recorded(start))
        start += kLoopUnitsPerBeat;
    wait(start, length);
}

void Looper::countAs(const Looper& other) noexcept
{
    const double bars = std::round((unit_ - other.unit_) / kLoopBarUnits);
    origin_ = other.origin_ + static_cast<std::int64_t>(bars) * kLoopBarUnits;
}

void Looper::land(const LoopSpec& next, double early) noexcept
{
    origin_ = static_cast<std::int64_t>(std::llround(unit_ / kLoopUnitsPerBeat + early)) * kLoopUnitsPerBeat;
    letGo();
    if (next.on() && next.valid())
        wait(origin_ + next.start, next.length);
}

void Looper::letGo() noexcept
{
    length_ = 0;
    waits_ = false;
    next_ = {};
    if (now_.loop)
        switchTo({}, true);
    else
        whole_ = true; // a loop just let go fades on under them
}

// The recording that runs has it from there on, or will
bool Looper::recorded(std::int64_t start) const noexcept
{
    if (perFrame_ <= 0)
        return static_cast<double>(start) >= unit_;
    const BeatMarks::Place now{static_cast<double>(ring_.written()), kLoopUnitsPerBeat / perFrame_};
    return marks_.at(beatsOf(static_cast<double>(start)), now, beatsOf(unit_)).frame >
           static_cast<double>(ring_.oldest()) - 1;
}

// Where a loop started for it to go on, at `from` on the master's beats, with the beat that is heard, or as far into it
// when it has not that one
std::int64_t Looper::turnFor(std::int64_t start, int length, double from) const noexcept
{
    const auto beat = [](double unit)
    { return static_cast<std::int64_t>(std::floor(unit / kLoopUnitsPerBeat)) * kLoopUnitsPerBeat; };
    const std::int64_t heard = start_ + beat(wrap(from - static_cast<double>(turn_), length_));
    const int whole = std::max(length, kLoopUnitsPerBeat);
    return beat(from) - static_cast<std::int64_t>(wrap(static_cast<double>(heard - start), whole));
}

// The held recording has the start of a loop, and will have the rest by the time it is played: it is heard at least a
// beat behind MAIN
bool Looper::runsOn(std::int64_t start, int length) const noexcept
{
    return grows_ && length >= kLoopUnitsPerBeat && start < heldEnd_ && start < turnFor(start, length, soon()) &&
           placeOf(static_cast<double>(start)).frame > static_cast<double>(held_.oldest()) - 1;
}

void Looper::changeTo(std::int64_t start, double from) noexcept
{
    if (start_ + length_ <= heldEnd_)
    {
        wasStart_ = start_;
        wasLength_ = length_;
    }
    turn_ = turnFor(start, next_.length, from);
    start_ = start;
    length_ = next_.length;
    next_ = {};
}

// The loop that plays becomes the next one when the held recording has it, or will in time. Whether it still waits for
// one, which starts at nextStart_.
bool Looper::change() noexcept
{
    if (! grows_ && ! filling_ && length_ > 0 && ! waits_ &&
        start_ + length_ > heldEnd_) // it ran on, and was cut short
    {
        const LoopSpec asked = next_.on() ? next_ : LoopSpec{length_, static_cast<int>(inRound(start_))};
        next_.length = wasLength_;
        changeTo(wasStart_, soon());
        next_ = asked;
    }
    if (! next_.on())
        return false;
    const std::int64_t first = start_ - inRound(start_) + next_.start;
    for (const int away : {0, -kLoopRoundUnits, kLoopRoundUnits})
        if (first + away >= origin_ && (fits(first + away, next_.length) || runsOn(first + away, next_.length)))
        {
            changeTo(first + away, soon());
            return false;
        }
    if (! grows_)
        return false;
    for (const int away : {0, kLoopRoundUnits})
    {
        nextStart_ = first + away;
        if (nextStart_ >= heldEnd_ ||
            placeOf(static_cast<double>(nextStart_)).frame > static_cast<double>(held_.oldest()) - 1)
            return true;
    }
    return false;
}

// Holds what was recorded as soon as the loop asked for has played, or ends in the next n frames or a fade after them
bool Looper::take(std::int64_t& start, int length, int n) noexcept
{
    while (! recorded(start)) // MAIN was not playing then, or the master's beats jumped: the next time round
        start += kLoopRoundUnits;
    const std::int64_t end = start + length;
    if (soon() + n * perFrame_ < static_cast<double>(end))
        return false;
    was_ = held_;
    held_ = ring_;
    heldMarks_ = marks_;
    filling_ = grows_ = true;
    anchor_ = {static_cast<double>(ring_.written()), kLoopUnitsPerBeat / perFrame_};
    anchorUnit_ = unit_ + kRounding;
    heldEnd_ = std::max(end, static_cast<std::int64_t>(std::floor(anchorUnit_)));
    begin_ = static_cast<double>(end) - kFade * perFrame_;
    return true;
}

// MAIN goes on into the held recording while a loop plays, as long as that keeps the round it is in
void Looper::grow(const float* left, const float* right, int n) noexcept
{
    const double round = placeOf(static_cast<double>(start_ - inRound(start_))).frame - kBefore;
    const double kept = std::max(round, static_cast<double>(held_.oldest()));
    grows_ = grows_ && length_ > 0 && ! waits_ &&
             static_cast<double>(held_.written() + static_cast<std::size_t>(n)) <=
                 kept + static_cast<double>(held_.capacity());
    if (! grows_)
        return;
    held_.write(left, right, static_cast<std::size_t>(n));
    heldMarks_ = marks_;
    heldEnd_ = std::max(heldEnd_, static_cast<std::int64_t>(std::floor(unit_ + n * perFrame_ + kRounding)));
}

void Looper::record(const float* left, const float* right, int n) noexcept
{
    // The beat this ends in, once
    const double beat = std::floor(beatsOf(unit_ + n * perFrame_)), perBeat = kLoopUnitsPerBeat / perFrame_;
    marks_.mark(static_cast<std::int64_t>(beat),
                {static_cast<double>(ring_.written()) + (beat - beatsOf(unit_)) * perBeat, perBeat});
    ring_.write(left, right, static_cast<std::size_t>(n));
    if (! filling_)
        return grow(left, right, n);
    held_ = ring_;
    heldMarks_ = marks_;
    if (unit_ + n * perFrame_ < static_cast<double>(heldEnd_))
        return;
    filling_ = false;
    recording_ = 1 - recording_;
    ring_.attach(storage_[static_cast<std::size_t>(recording_)], frames_, held_.written());
}

void Looper::follow(const FxClock& clock) noexcept
{
    perFrame_ = std::max(clock.perFrame, 1e-9) * kLoopUnitsPerBeat;
    const double off = std::remainder(clock.beat * kLoopUnitsPerBeat - unit_, kLoopBarUnits);
    unit_ += off;
    if (std::fabs(off) <= kJumpUnits)
        return;
    marks_.clear();
    grows_ = false;
    if (! filling_)
        ring_.forget();
}

// How far into the loop the master's place is, in units. A loop's end comes a fade early, so that its first frame is
// whole: this counts from there.
double Looper::phase() const noexcept
{
    return wrap(soon() - static_cast<double>(turn_), length_);
}

void Looper::switchTo(Voice next, bool whole) noexcept
{
    const float g = fade_ > 0 && ! whole_ ? 1.0f - static_cast<float>(fade_) / kFade : 1.0f;
    before_ = now_;
    from_ = g;
    now_ = next;
    whole_ = whole;
    fade_ = kFade;
}

// n frames of the held recording from v on, silence where it has none, and v moved past them
void Looper::read(Voice& v, int n, double rate, float* out) const noexcept
{
    std::array<float, std::size_t{2} * (kFastestRate * kRun + 4)> in; // the frames at most, and the cubic's neighbours
    const CaptureRing& from = v.was ? was_ : held_;
    const double base = std::floor(v.at);
    const auto first = static_cast<std::int64_t>(base) - 1;
    const int count = static_cast<int>(std::ceil(n * rate)) + 4;
    for (int i = 0; i < count;)
    {
        const std::int64_t f = first + i;
        const auto oldest = static_cast<std::int64_t>(from.oldest()), end = static_cast<std::int64_t>(from.written());
        const bool has = f >= oldest && f < end;
        const std::int64_t until = has ? end : f < oldest ? oldest : f + count;
        const int run = static_cast<int>(std::min<std::int64_t>(until - f, count - i));
        float* to = in.data() + 2 * i;
        if (has)
            from.read(static_cast<std::uint64_t>(f), static_cast<std::size_t>(run), to);
        else
            std::fill(to, to + 2 * run, 0.0f);
        i += run;
    }
    const double offset = v.at - base;
    for (int i = 0; i < n; ++i)
    {
        const double x = offset + i * rate;
        const int k = static_cast<int>(x);
        const float* s = in.data() + 2 * k;
        const auto t = static_cast<float>(x - k);
        out[2 * i] = cubic(s[0], s[2], s[4], s[6], t);
        out[2 * i + 1] = cubic(s[1], s[3], s[5], s[7], t);
    }
    v.at += n * rate;
}

void Looper::run(float* left, float* right, int n, double rate) noexcept
{
    if (! now_.loop && fade_ == 0)
        return;
    std::array<float, std::size_t{2} * kRun> a, b;
    const auto fill = [&](Voice& v, std::array<float, std::size_t{2} * kRun>& into)
    {
        if (v.loop)
            read(v, n, rate, into.data());
        else
            for (int i = 0; i < n; ++i)
            {
                into[static_cast<std::size_t>(2 * i)] = left[i];
                into[static_cast<std::size_t>(2 * i + 1)] = right[i];
            }
    };
    fill(now_, a);
    if (fade_ > 0)
    {
        fill(before_, b);
        for (int i = 0; i < n; ++i)
        {
            const float old = static_cast<float>(fade_ - i) / kFade;
            const float in = whole_ ? 1.0f : 1.0f - old;
            for (std::size_t c = 0; c < 2; ++c)
            {
                const std::size_t k = static_cast<std::size_t>(2 * i) + c;
                a[k] = in * a[k] + from_ * old * b[k];
            }
        }
        fade_ -= n;
    }
    for (int i = 0; i < n; ++i)
    {
        left[i] = a[static_cast<std::size_t>(2 * i)];
        right[i] = a[static_cast<std::size_t>(2 * i + 1)];
    }
}

void Looper::process(float* left, float* right, int n, const FxClock& clock, bool heard, std::int64_t toLand) noexcept
{
    if (frames_ == 0 || n <= 0)
        return;
    follow(clock);
    if (! heard)
        grows_ = false;
    if (! heard && ! filling_)
        ring_.forget(); // a pause is no part of a loop
    if (waits_ && fade_ == 0 && ! filling_)
    {
        waits_ = ! take(start_, length_, n);
        turn_ = start_;
    }
    bool changes = change();
    if (next_.on() && ! changes && heard && fade_ == 0 && ! filling_) // a pause cut the held one short: a new one
    {
        const auto here = static_cast<std::int64_t>(std::floor(unit_ + kRounding));
        std::int64_t start = here - inRound(here) + next_.start;
        if (take(start, next_.length, n))
        {
            changeTo(start, std::max(soon(), static_cast<double>(start + next_.length) + kRounding));
            now_.was = now_.loop;
        }
    }
    record(left, right, n);
    const bool loops = length_ > 0 && ! waits_ && heard;
    const double pace = loops ? placeOf(static_cast<double>(start_) + phase()).framesPerBeat : anchor_.framesPerBeat;
    double rate = std::clamp(beatsOf(perFrame_) * pace, kSlowestRate, double{kFastestRate});
    const bool same = std::fabs(rate - 1.0) < kSameRate;
    if (same)
        rate = 1.0;
    for (int done = 0; done < n;)
    {
        int count = std::min(n - done, kRun);
        if (done > 0 && changes)
            changes = change();
        if (changes) // on a beat or as its OUT plays, a fade early as every time round
        {
            const double out = static_cast<double>(nextStart_ + next_.length) - unit_ - kRounding;
            const int toOut = static_cast<int>(std::ceil(std::min(out / perFrame_, 1e6))) - kFade;
            changes = toOut > 0;
            const double toBeat = kLoopUnitsPerBeat - wrap(soon(), kLoopUnitsPerBeat);
            if (changes)
                count = std::min({count, toOut, static_cast<int>(std::ceil(std::min(toBeat / perFrame_, 1e6)))});
            else
                changeTo(nextStart_, soon());
        }
        const std::int64_t toEnd = toLand - done - kFade; // to where it gives way
        const int toBegin = static_cast<int>(std::ceil(std::clamp((begin_ - unit_ - kRounding) / perFrame_, 0.0, 1e6)));
        if (loops && toBegin == 0)
            begin_ = kBegun;
        else if (loops)
            count = std::min(count, toBegin);
        const bool on = loops && toBegin == 0 && toEnd > 0;
        if (on)
            count = static_cast<int>(std::min<std::int64_t>(count, toEnd));
        if (fade_ > 0)
            count = std::min(count, fade_);
        else if (on)
        {
            double at = placeOf(static_cast<double>(start_) + phase() - kFade * perFrame_).frame;
            if (same)
                at = std::round(at);
            if (! now_.loop || now_.was || std::fabs(at - now_.at) > kDriftFrames)
                switchTo({true, at}, false);
        }
        else if (now_.loop && ! (now_.was && loops && toBegin > 0 && toEnd > 0)) // else up to the new one's start
            switchTo({}, false);
        if (on && now_.loop && fade_ == 0) // up to where it goes round
        {
            count = std::clamp(static_cast<int>(std::ceil((length_ - phase()) / perFrame_)), 1, count);
        }
        if (fade_ > 0)
            count = std::min(count, fade_);
        run(left + done, right + done, count, rate);
        unit_ += count * perFrame_;
        done += count;
    }
}

double Looper::roundBeat() const noexcept
{
    return wrap(unit_ - static_cast<double>(origin_), kLoopRoundUnits) / kLoopUnitsPerBeat;
}

LoopState Looper::state() const noexcept
{
    LoopState s;
    s.beat = static_cast<float>(roundBeat());
    if (length_ == 0)
        return s;
    s.spec = {length_, static_cast<int>(inRound(start_))};
    s.next = next_;
    s.waits = waits_;
    if (! waits_)
        s.progress = static_cast<float>(wrap(unit_ - static_cast<double>(turn_), length_) / length_);
    return s;
}

double Looper::beatsToOut() const noexcept
{
    return std::max(beatsOf(static_cast<double>(start_ + length_) - unit_), 0.0);
}

double Looper::framesToStart() const noexcept
{
    return perFrame_ > 0 ? (static_cast<double>(turn_) - unit_) / perFrame_ : 0;
}
} // namespace engine
