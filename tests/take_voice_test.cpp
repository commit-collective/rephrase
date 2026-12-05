// A take's own sound (engine/TakeVoice.h): the pitch shift keeps the take's length and place, the filter is flat in
// the middle, and the knobs stay in their bounds.
#include "engine/TakeVoice.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <vector>

namespace
{
int failures = 0;
#define CHECK(x)                                                    \
    do                                                              \
    {                                                               \
        if (! (x))                                                  \
        {                                                           \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); \
            ++failures;                                             \
        }                                                           \
    } while (0)

constexpr float kRate = 44100;
constexpr float kPi = 3.14159265f;

std::vector<float> sine(std::uint32_t frames, float hz)
{
    std::vector<float> b(2 * frames);
    for (std::uint32_t i = 0; i < frames; ++i)
        b[2 * i] = b[2 * i + 1] = std::sin(2 * kPi * hz * static_cast<float>(i) / kRate);
    return b;
}

int crossings(const std::vector<float>& s)
{
    int n = 0;
    for (std::size_t i = 1; i < s.size(); ++i)
        n += (s[i - 1] < 0) != (s[i] < 0);
    return n;
}

void pitch()
{
    constexpr std::uint32_t n = 44100; // a second, looping
    auto buf = sine(n, 441);
    const engine::TakeLoop audio {{buf.data(), n}, 0, n};
    // Pitch 0: the take as it is, frame for frame
    {
        engine::GrainPitch g;
        bool same = true;
        for (std::uint32_t i = 0; i < n; ++i)
        {
            float l, r;
            g.next(audio, i, 1.0f, l, r);
            same = same && l == buf[2 * i] && r == buf[2 * i + 1];
        }
        CHECK(same);
    }
    // +12: an octave up, a frame out for every frame in, so the length and the bars stay
    for (const int st : {12, -12, 7})
    {
        engine::GrainPitch g;
        std::vector<float> out;
        for (std::uint32_t round = 0; round < 3; ++round)
            for (std::uint32_t i = 0; i < n; ++i)
            {
                float l, r;
                g.next(audio, i, engine::pitchRatio(st), l, r);
                if (round == 2)
                    out.push_back(l);
            }
        CHECK(out.size() == n);
        const float want = 2.0f * 441 * engine::pitchRatio(st);
        const float got = static_cast<float>(crossings(out));
        CHECK(std::fabs(got - want) / want < 0.03f);
    }
    // The shift stays on the take's place: a click at its top is heard at its top, not later
    {
        std::vector<float> marks(2 * n, 0.0f);
        for (int i = 0; i < 200; ++i)
            marks[2 * static_cast<std::size_t>(i)] = marks[2 * static_cast<std::size_t>(i) + 1] = 1;
        const engine::TakeLoop m {{marks.data(), n}, 0, n};
        engine::GrainPitch g;
        float early = 0, late = 0;
        for (std::uint32_t round = 0; round < 2; ++round)
            for (std::uint32_t i = 0; i < n; ++i)
            {
                float l, r;
                g.next(m, i, engine::pitchRatio(12), l, r);
                if (round == 1 && i < engine::kGrainFrames)
                    early += std::fabs(l);
                else if (round == 1 && i < n - 2 * engine::kGrainFrames) // a grain near the end reads on round
                    late += std::fabs(l);
            }
        CHECK(early > 1 && late < 1e-3f);
    }
}

// A shortened round: the grains stay inside it, and its wrap is blended, without a step.
void shortRound()
{
    constexpr std::uint32_t n = 44100;
    std::vector<float> ramp(2 * n, 0.0f);
    for (std::uint32_t i = 0; i < n; ++i)
        ramp[2 * i] = ramp[2 * i + 1] = static_cast<float>(i) / n;
    for (std::uint32_t i = 30000; i < 30200; ++i) // a hit well past the round
        ramp[2 * i] = ramp[2 * i + 1] = 5;
    const engine::TakeLoop round {{ramp.data(), n}, 1000, 4000};
    for (const int st : {0, 12})
    {
        engine::GrainPitch g;
        float loudest = 0, step = 0, prev = -1;
        for (std::uint32_t k = 0; k < 10; ++k)
            for (std::uint32_t at = 0; at < round.loop; ++at)
            {
                float l, r;
                g.next(round, at, engine::pitchRatio(st), l, r);
                loudest = std::max(loudest, l);
                if (st == 0 && prev >= 0)
                    step = std::max(step, std::fabs(l - prev));
                prev = l;
            }
        CHECK(loudest < 1); // the hit is never heard
        if (st == 0)
            CHECK(step < 50.0f / n); // blended over the seam: a bare wrap would step by 4000 / n
    }
}

float level(engine::DjFilter& f, int step, float hz)
{
    auto buf = sine(8192, hz);
    float peak = 0;
    for (std::uint32_t i = 0; i < 8192; ++i)
    {
        float l = buf[2 * i], r = buf[2 * i + 1];
        f.next(step, kRate, l, r);
        if (i > 4096)
            peak = std::max(peak, std::fabs(l));
    }
    return peak;
}

void filter()
{
    // Flat in the middle: the take as it is
    {
        engine::DjFilter f;
        auto buf = sine(4096, 1000);
        bool same = true;
        for (std::uint32_t i = 0; i < 4096; ++i)
        {
            float l = buf[2 * i], r = buf[2 * i + 1];
            f.next(0, kRate, l, r);
            same = same && l == buf[2 * i] && r == buf[2 * i + 1];
        }
        CHECK(same);
    }
    engine::DjFilter lp, hp;
    CHECK(level(lp, -engine::kFilterSteps, 5000) < 0.01f); // low-pass closed: the highs gone
    lp.reset();
    CHECK(level(lp, -engine::kFilterSteps, 40) > 0.8f);    // the lows kept
    CHECK(level(hp, engine::kFilterSteps, 100) < 0.05f);   // high-pass closed: the lows gone
    hp.reset();
    CHECK(level(hp, engine::kFilterSteps, 15000) > 0.8f);
    // Turned at once to the end, it moves there smoothly: no step bigger than the sine's own
    engine::DjFilter f;
    auto buf = sine(4096, 200);
    float prev = 0, jump = 0;
    for (std::uint32_t i = 0; i < 4096; ++i)
    {
        float l = buf[2 * i], r = buf[2 * i + 1];
        f.next(i < 1000 ? 0 : -engine::kFilterSteps, kRate, l, r);
        if (i > 0)
            jump = std::max(jump, std::fabs(l - prev));
        prev = l;
    }
    CHECK(jump < 0.05f);
    // Across the centre in one go, low-pass to high-pass: no jump either
    engine::DjFilter across;
    prev = 0;
    jump = 0;
    auto bass = sine(8192, 60);
    for (std::uint32_t i = 0; i < 8192; ++i)
    {
        float l = bass[2 * i], r = bass[2 * i + 1];
        across.next(i < 3000 ? -engine::kFilterSteps / 2 : engine::kFilterSteps / 2, kRate, l, r);
        if (i > 0)
            jump = std::max(jump, std::fabs(l - prev));
        prev = l;
    }
    CHECK(jump < 0.02f);
}

void knobs()
{
    using engine::stepControl;
    engine::TakeControls c;
    c = stepControl(c, 1, 10, false, 4, 12);
    CHECK(c.levelDb == 6);
    c = stepControl(c, 1, -100, false, 4, 12);
    CHECK(c.levelDb == engine::TakeControls::kLevelOff && engine::levelGain(c.levelDb) == 0);
    c = stepControl(c, 1, 3, true, 4, 12); // SHIFT + turn: back to 0
    CHECK(c.levelDb == 0);
    c = stepControl(c, 2, 20, false, 4, 12);
    CHECK(c.pitch == 12);
    c = stepControl(c, 2, -30, false, 4, 7);
    CHECK(c.pitch == -7);
    c = stepControl(c, 3, -25, false, 4, 12);
    CHECK(c.filter == -engine::kFilterSteps);
    // START: sixteenths of a beat, around the take
    c = stepControl(c, 4, -1, false, 4, 12);
    CHECK(c.start16 == 63);
    c = stepControl(c, 4, 2, false, 4, 12);
    CHECK(c.start16 == 1);
    // LENGTH: from all of it, halved down to a quarter beat, never past what was recorded
    c = stepControl(c, 5, 1, false, 4, 12);
    CHECK(c.lengthQuarters == 0); // already all four beats
    c = stepControl(c, 5, -1, false, 4, 12);
    CHECK(c.lengthQuarters == 8);
    c = stepControl(c, 5, -10, false, 4, 12);
    CHECK(c.lengthQuarters == 1);
    c = stepControl(c, 5, 1, false, 4, 12);
    CHECK(c.lengthQuarters == 2);
    c = stepControl(c, 5, 5, false, 4, 12);
    CHECK(c.lengthQuarters == 0);
    c = stepControl(engine::TakeControls {}, 5, -5, false, 3, 12); // 3 beats: 1 1/2, 3/4, then no further
    CHECK(c.lengthQuarters == 3);
}

// What a pitched take costs on this machine, for a rough idea next to an unpitched one.
void cost()
{
    constexpr std::uint32_t n = 44100;
    auto buf = sine(n, 441);
    const engine::TakeLoop audio {{buf.data(), n}, 0, n};
    engine::GrainPitch g;
    float sum = 0;
    const auto t0 = std::chrono::steady_clock::now();
    for (int k = 0; k < 20; ++k)
        for (std::uint32_t i = 0; i < n; ++i)
        {
            float l, r;
            g.next(audio, i, 1.5f, l, r);
            sum += l;
        }
    const double us = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count();
    std::printf("take voice: a pitched take, %.1f ns a frame on the host (%g)\n", us * 1000.0 / (20.0 * n),
                static_cast<double>(sum) * 0.0);
}
} // namespace

int main()
{
    pitch();
    shortRound();
    filter();
    knobs();
    cost();
    if (failures == 0)
        std::printf("take voice: all passed\n");
    return failures == 0 ? 0 : 1;
}
