// The input deck's track in PHONES, played from its file: what its takes are read from, heard without LINE IN. A worker
// fills a ring with the track round where the deck is (app/TrackReader.h), the UI says where that is, and the audio
// thread plays there, a little faster or slower when it drifts. Plain code, tested on the host
// (tests/track_sound_test.cpp).
#pragma once

#include "base/rt/TripleBuffer.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace engine
{
// Where the track is heard, in ms from the start of its beat grid's time
struct TrackPlace
{
    std::uint8_t id = 0;         // the track in the ring, 1 to 127. 0: silence
    std::int64_t atNs = 0;       // when it is at `ms`, on the monotonic clock
    double ms = 0, speed = 1;    // ms of the track in a ms of time
    double fromMs = 0, toMs = 0; // it goes round in there, unless they are the same
};

class TrackSound
{
public:
    static constexpr std::size_t kFrames = std::size_t{1} << 21; // 43 s at 48 kHz: the longest take, and some more

    // Before any other thread uses it
    void prepare()
    {
        if (cells_.empty())
            cells_ = std::vector<std::atomic<std::uint32_t>>(kFrames);
    }

    // What the ring holds: the frames [from, to) of a track, at its own rate
    struct Range
    {
        std::uint8_t id = 0;
        std::int64_t from = 0, to = 0;
    };
    Range range() const noexcept
    {
        const std::uint64_t v = range_.load(std::memory_order_acquire);
        Range r;
        r.id = static_cast<std::uint8_t>(v >> (kFromBits + kCountBits));
        r.from = static_cast<std::int64_t>((v >> kCountBits) & ((std::uint64_t{1} << kFromBits) - 1));
        r.to = r.from + static_cast<std::int64_t>(v & ((std::uint64_t{1} << kCountBits) - 1));
        return r;
    }
    double rate() const noexcept { return rate_.load(std::memory_order_relaxed); }

    // [the worker that fills it] Empty, to be filled from the frame `from` on
    void restart(std::uint8_t id, double rate, std::int64_t from) noexcept
    {
        store({id, std::max<std::int64_t>(from, 0), std::max<std::int64_t>(from, 0)});
        rate_.store(static_cast<float>(rate), std::memory_order_relaxed);
    }
    // [the same] The next frames, over the oldest ones when it is full
    void append(const float* stereo, std::size_t frames, float gain) noexcept
    {
        Range r = range();
        if (cells_.empty() || frames > kFrames)
            return;
        const std::int64_t to = r.to + static_cast<std::int64_t>(frames);
        r.from = std::max(r.from, to - static_cast<std::int64_t>(kFrames));
        r.from = std::min(r.from, r.to);
        store(r);
        std::atomic_thread_fence(std::memory_order_seq_cst); // given up before they are written over
        for (std::size_t i = 0; i < frames; ++i)
            cells_[(static_cast<std::size_t>(r.to) + i) & (kFrames - 1)].store(
                pack(stereo[2 * i] * gain, stereo[2 * i + 1] * gain), std::memory_order_relaxed);
        r.to = to;
        store(r);
    }

    // [UI thread]
    void place(const TrackPlace& p) noexcept
    {
        place_.write() = p;
        place_.publish();
    }

    // [audio thread] Adds it to PHONES. `heardNs` is when the first frame is heard.
    void process(float* l, float* r, int frames, double heardNs, double nsPerFrame) noexcept
    {
        const TrackPlace& p = place_.read();
        const Range held = range();
        const double rate = this->rate();
        if (held.id != playing_)
        {
            now_ = old_ = {};
            playing_ = held.id;
        }
        const bool on = p.id != 0 && p.id == held.id && rate > 0 && ! cells_.empty();
        if (! on && now_.gain <= 0 && old_.gain <= 0)
            return;
        const double from = p.fromMs / 1000 * rate, round = (p.toMs - p.fromMs) / 1000 * rate;
        if (on)
        {
            const double at = (p.ms + (heardNs - static_cast<double>(p.atNs)) * 1e-6 * p.speed) / 1000 * rate;
            const double target = round > 0 ? wrap(at - from, round) + from : at;
            double off = target - now_.at;
            if (round > 0) // the short way round
                off = wrap(off + round / 2, round) - round / 2;
            const bool out = round > 0 && (now_.at < from - kNear * rate || now_.at > from + round + kNear * rate);
            if ((now_.gain <= 0 || out || std::fabs(off) > kNear * rate) && old_.gain <= 0)
            {
                jump(target);
                off = 0;
            }
            step_ = p.speed * rate * nsPerFrame * 1e-9 * (1 + std::clamp(off / (kCatchUp * rate), -kNudge, kNudge));
        }
        for (int i = 0; i < frames; ++i)
        {
            if (on && round > 0 && now_.at >= from + round && old_.gain <= 0)
                jump(now_.at - round);
            float left = 0, right = 0;
            add(now_, held, on, left, right);
            add(old_, held, false, left, right);
            if (l != nullptr)
                l[i] += left;
            if (r != nullptr)
                r[i] += right;
        }
    }

private:
    static constexpr int kCountBits = 22, kFromBits = 35;
    static constexpr double kNear = 0.05;      // seconds off the deck past which it jumps there
    static constexpr double kCatchUp = 0.5;    // seconds it takes over less than that
    static constexpr double kNudge = 0.003;    // the most its speed changes for it: 5 cents
    static constexpr float kFade = 1 / 128.0f; // a jump crossfades over 3 ms

    struct Voice
    {
        double at = 0; // the frame
        float gain = 0;
    };

    static double wrap(double x, double length) noexcept { return x - length * std::floor(x / length); }
    static std::uint32_t pack(float l, float r) noexcept
    {
        const auto one = [](float x)
        {
            return static_cast<std::uint32_t>(
                static_cast<std::uint16_t>(static_cast<std::int16_t>(std::lrint(std::clamp(x, -1.0f, 1.0f) * 32767))));
        };
        return one(l) << 16 | one(r);
    }
    void store(const Range& r) noexcept
    {
        range_.store(std::uint64_t{r.id} << (kFromBits + kCountBits) |
                         static_cast<std::uint64_t>(r.from) << kCountBits | static_cast<std::uint64_t>(r.to - r.from),
                     std::memory_order_release);
    }
    void jump(double to) noexcept
    {
        old_ = now_;
        now_ = {to, 0};
    }
    void add(Voice& v, const Range& held, bool on, float& left, float& right) const noexcept
    {
        const auto frame = static_cast<std::int64_t>(std::floor(v.at));
        const auto t = static_cast<float>(v.at - static_cast<double>(frame));
        v.at += step_;
        if (frame < held.from + 1 || frame + 2 >= held.to)
        {
            v.gain = 0;
            return;
        }
        // Out in time for the end of what is there
        const bool stays = on && static_cast<double>(held.to - frame - 3) > step_ / static_cast<double>(kFade);
        v.gain = stays ? std::min(1.0f, v.gain + kFade) : std::max(0.0f, v.gain - kFade);
        if (v.gain <= 0)
            return;
        std::uint32_t c[4];
        for (std::size_t k = 0; k < 4; ++k)
            c[k] = cells_[(static_cast<std::size_t>(frame - 1) + k) & (kFrames - 1)].load(std::memory_order_relaxed);
        const auto side = [&](int shift)
        {
            const auto s = [&](std::size_t k)
            { return static_cast<float>(static_cast<std::int16_t>(static_cast<std::uint16_t>(c[k] >> shift))); };
            const float a = s(0), b = s(1), d = s(2), e = s(3);
            const float slopeB = 0.5f * (d - a), slopeD = 0.5f * (e - b), rise = b - d;
            const float bend = slopeB + rise, curve = bend + rise + slopeD;
            return (((curve * t - (bend + curve)) * t + slopeB) * t + b) * (1 / 32767.0f);
        };
        left += side(16) * v.gain;
        right += side(0) * v.gain;
    }

    std::vector<std::atomic<std::uint32_t>> cells_; // both sides of a frame, 16 bits each
    std::atomic<std::uint64_t> range_{0};
    std::atomic<float> rate_{0};
    base::rt::TripleBuffer<TrackPlace> place_;
    // The audio thread's
    Voice now_, old_; // where it plays, and what fades out after a jump
    double step_ = 1;
    std::uint8_t playing_ = 0;
};
} // namespace engine
