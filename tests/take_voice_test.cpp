// A take's own sound (engine/TakeVoice.h): the pitch shift keeps the take's length and place, the filter is flat in
// the middle, and the knobs stay in their bounds.
#include "app/Params.h"
#include "engine/TakeVoice.h"
#include "gui/screens/home/TakeShares.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <vector>

namespace
{
int failures = 0;
#define CHECK(x)                                                                                                       \
    do                                                                                                                 \
    {                                                                                                                  \
        if (! (x))                                                                                                     \
        {                                                                                                              \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #x);                                                   \
            ++failures;                                                                                                \
        }                                                                                                              \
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
    const engine::TakeLoop audio{{buf.data(), n}, 0, static_cast<float>(n)};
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
        const engine::TakeLoop m{{marks.data(), n}, 0, static_cast<float>(n)};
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
    // Back to 0 after a shift either way: it settles on exactly 1 and plays the take as it is again
    for (const int st : {24, 12, 7, 1, -1, -7, -12, -24})
    {
        engine::GrainPitch g;
        float l, r;
        for (std::uint32_t i = 0; i < n; ++i)
            g.next(audio, i, engine::pitchRatio(st), l, r);
        for (std::uint32_t i = 0; i < n; ++i)
            g.next(audio, i, 1.0f, l, r);
        CHECK(g.ratio() == 1.0f);
        g.next(audio, 100, 1.0f, l, r);
        CHECK(l == buf[200] && r == buf[201]);
    }
    // Any control eased toward a target lands on it
    for (const float from : {2.0f, 0.5f, 0.0f, 1.01f, -0.7f})
        for (const float to : {1.0f, 0.5f, 0.0f, 0.3f})
        {
            float v = from;
            for (int i = 0; i < 50000; ++i)
                engine::easeToward(v, to, 0.002f);
            CHECK(v == to);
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
    const engine::TakeLoop round{{ramp.data(), n}, 1000, 4000};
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
    CHECK(level(lp, -engine::kFilterSteps, 40) > 0.8f);  // the lows kept
    CHECK(level(hp, engine::kFilterSteps, 100) < 0.05f); // high-pass closed: the lows gone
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

// Performing mode's knob `knob` turned, or tapped, on a take of `beats` beats
engine::TakeControls stepControl(const engine::TakeControls& c, int knob, int steps, bool fine, int beats, int range)
{
    app::ParamContext ctx;
    ctx.beats = beats;
    ctx.pitchRange = range;
    return app::editControl(c, {app::knobParam(app::kTakeKnobs, knob), 0, app::ParamEdit::Kind::Step, steps, fine},
                            ctx);
}

engine::TakeControls resetControl(const engine::TakeControls& c, int knob, int beats)
{
    app::ParamContext ctx;
    ctx.beats = beats;
    return app::editControl(c, {app::knobParam(app::kTakeKnobs, knob), 0, app::ParamEdit::Kind::Reset, 0, false}, ctx);
}

// LENGTH set outright, as MIDI would, brings START down to a slice of it as a turn does
void setLength()
{
    using app::ParamEdit;
    using app::ParamId;
    app::ParamContext ctx;
    ctx.beats = 8;
    engine::TakeControls c;
    c = app::editControl(c, {ParamId::Loop, 0, ParamEdit::Kind::Set, 8, false}, ctx); // 2 beats
    CHECK(c.lengthQuarters == 8);
    c = app::editControl(c, {ParamId::Start, 0, ParamEdit::Kind::Set, 3 * 32, false}, ctx); // the fourth slice
    CHECK(c.start16 == 96);
    const auto turned = stepControl(c, 5, 1, false, 8, 12);
    const auto set = app::editControl(c, {ParamId::Loop, 0, ParamEdit::Kind::Set, 16, false}, ctx);
    CHECK(set == turned && set.lengthQuarters == 16 && set.start16 == 64);
    CHECK(app::editControl(c, {ParamId::Loop, 0, ParamEdit::Kind::Set, 7, false}, ctx).lengthQuarters == 4);
    CHECK(app::editControl(c, {ParamId::Loop, 0, ParamEdit::Kind::Set, 0, false}, ctx).lengthQuarters == 0);
    CHECK(app::editControl(c, {ParamId::Loop, 0, ParamEdit::Kind::Set, 99, false}, ctx).lengthQuarters == 0);
    CHECK(app::editControl(c, {ParamId::Pitch, 0, ParamEdit::Kind::Set, 5000, false}, ctx).cents == 1200);
}

void knobs()
{
    engine::TakeControls c;
    c = stepControl(c, 1, 10, false, 4, 12);
    CHECK(c.level10 == 60);
    c = stepControl(c, 1, -100, false, 4, 12);
    CHECK(c.level10 == engine::TakeControls::kLevelOff && engine::levelGain(c.level10) == 0);
    c = resetControl(c, 1, 4); // a tap on its label: back to 0
    CHECK(c.level10 == 0);
    c = stepControl(c, 1, -3, true, 4, 12); // SHIFT: a tenth of a dB a click
    CHECK(c.level10 == -3 && std::fabs(engine::levelGain(c.level10) - std::pow(10.0f, -0.015f)) < 1e-6f);
    c = stepControl(c, 1, 1, false, 4, 12); // then whole dB from there
    CHECK(c.level10 == 7);
    c = stepControl(c, 2, 20, false, 4, 12);
    CHECK(c.cents == 1200);
    c = stepControl(c, 2, -30, false, 4, 7);
    CHECK(c.cents == -700);
    c = stepControl(c, 2, 25, true, 4, 7); // SHIFT: a cent a click
    CHECK(c.cents == -675 && std::fabs(engine::pitchRatio(-6.75f) - std::exp2(-6.75f / 12)) < 1e-6f);
    c = stepControl(c, 2, -50, true, 4, 7); // kept to the range
    CHECK(c.cents == -700);
    {
        // FILTER, START and LENGTH have no finer step: SHIFT steps as usual
        engine::TakeControls f;
        CHECK(stepControl(f, 3, 2, true, 4, 12) == stepControl(f, 3, 2, false, 4, 12));
        CHECK(stepControl(f, 5, -1, true, 4, 12) == stepControl(f, 5, -1, false, 4, 12));
        CHECK(stepControl(f, 6, 1, true, 4, 12).position == 1);
    }
    c = stepControl(c, 3, -25, false, 4, 12);
    CHECK(c.filter == -engine::kFilterSteps);
    // START with all of it: the take's top only
    c = stepControl(c, 4, 3, false, 4, 12);
    CHECK(c.start16 == 0);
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
    c = stepControl(engine::TakeControls{}, 5, -5, false, 3, 12); // 3 beats: 1 1/2, 3/4, then no further
    CHECK(c.lengthQuarters == 3);
    // START in slices of LENGTH: an 8-beat take at 2 beats starts on beat 1, 3, 5 or 7, and wraps
    engine::TakeControls s;
    s = stepControl(s, 5, -2, false, 8, 12);
    CHECK(s.lengthQuarters == 8);
    s = stepControl(s, 4, 1, false, 8, 12);
    CHECK(s.start16 == 32); // beat 3
    s = stepControl(s, 4, 2, false, 8, 12);
    CHECK(s.start16 == 96); // beat 7
    s = stepControl(s, 4, 1, false, 8, 12);
    CHECK(s.start16 == 0); // around to beat 1
    s = stepControl(s, 4, -1, false, 8, 12);
    CHECK(s.start16 == 96);
    // LENGTH snaps START down to a slice of the new length: beat 7 at 4 beats is beat 5, at all of it beat 1
    s = stepControl(s, 5, 1, false, 8, 12);
    CHECK(s.lengthQuarters == 16 && s.start16 == 64);
    s = stepControl(s, 5, -1, false, 8, 12); // halved again, it stays on beat 5
    CHECK(s.lengthQuarters == 8 && s.start16 == 64);
    s = stepControl(s, 5, 5, false, 8, 12);
    CHECK(s.lengthQuarters == 0 && s.start16 == 0);
    s = stepControl(s, 4, 3, true, 8, 12);
    CHECK(s.start16 == 0);
    // POSITION: frames either way up to its reach, back to 0 with a tap on its label
    engine::TakeControls q;
    q = stepControl(q, 6, -5, false, 4, 12);
    CHECK(q.position == -5);
    q = stepControl(q, 6, 100000, false, 4, 12);
    CHECK(q.position == engine::kPositionMax);
    q = stepControl(q, 6, -300000, false, 4, 12);
    CHECK(q.position == -engine::kPositionMax);
    q = resetControl(q, 6, 4);
    CHECK(q.position == 0);
}

// What a take costs on this machine, for a rough idea: as it is, pitched down, and read fast with the band limit.
void cost()
{
    constexpr std::uint32_t n = 44100;
    auto buf = sine(n, 441);
    const engine::TakeLoop audio{{buf.data(), n}, 0, static_cast<float>(n)};
    const struct
    {
        const char* what;
        float ratio;
    } cases[]{{"as it is", 1.0f}, {"pitched down", 0.8f}, {"pitched up, band-limited", 1.5f}};
    for (const auto& c : cases)
    {
        engine::GrainPitch g;
        float sum = 0;
        const auto t0 = std::chrono::steady_clock::now();
        for (int k = 0; k < 20; ++k)
            for (std::uint32_t i = 0; i < n; ++i)
            {
                float l, r;
                g.next(audio, i, c.ratio, l, r);
                sum += l;
            }
        const double us = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count();
        std::printf("take voice: %s, %.1f ns a frame on the host (%g)\n", c.what, us * 1000.0 / (20.0 * n),
                    static_cast<double>(sum) * 0.0);
    }
}

// Read twice as fast as it was cut, an 18 kHz tone would fold back to 8.1 kHz: the band limit takes it down, and a
// 2 kHz tone, 4 kHz once read fast, comes through.
void bandLimit()
{
    constexpr std::uint32_t n = 44100;
    for (const auto& [hz, quiet] : {std::pair{18000.0f, true}, std::pair{2000.0f, false}})
    {
        auto buf = sine(n, hz);
        const engine::TakeLoop audio{{buf.data(), n}, 0, static_cast<float>(n)};
        engine::GrainPitch g;
        double at = 0, power = 0;
        for (int i = 0; i < 16384; ++i)
        {
            float l, r;
            g.next(audio, at, 1.0f, l, r, 2.0f);
            at += 2;
            if (at >= n)
                at -= n;
            if (i >= 4096)
                power += static_cast<double>(l) * static_cast<double>(l);
        }
        const double rms = std::sqrt(power / (16384 - 4096));
        CHECK(quiet ? rms < 0.1 : rms > 0.6);
    }
}

// Read four times as fast, a 20 kHz tone would fold back to 8.2 kHz: the four reads a frame take it down too
void bandLimitFaster()
{
    constexpr std::uint32_t n = 44100;
    auto buf = sine(n, 20000.0f);
    const engine::TakeLoop audio{{buf.data(), n}, 0, static_cast<float>(n)};
    engine::GrainPitch g;
    double at = 0, power = 0;
    for (int i = 0; i < 16384; ++i)
    {
        float l, r;
        g.next(audio, at, 1.0f, l, r, 4.0f);
        at += 4;
        if (at >= n)
            at -= n;
        if (i >= 4096)
            power += static_cast<double>(l) * static_cast<double>(l);
    }
    CHECK(std::sqrt(power / (16384 - 4096)) < 0.1);
}

// Slowed back under the line, the band limit fades out: a bright take does not step from filtered to dry
void bandLimitFades()
{
    engine::AntiAlias a;
    a.engage(1.2f);
    float most = 0, before = 0;
    for (int i = 0; i < 2000; ++i)
    {
        if (i == 1000)
            a.engage(1.0f);
        float l = i % 2 == 0 ? 1.0f : -1.0f, r = l;
        const float more[3]{l, l, l};
        a.next(l, r, more, more);
        if (i == 999)
            before = std::fabs(l);
        if (i >= 1000 && i < 1010)
            most = std::max(most, std::fabs(l));
    }
    CHECK(before < 0.05f && most < 0.1f);
    CHECK(! a.active());
}

// The first PITCH turn just after a take starts partway in: both grains read where it plays, so the sound goes on
void anchoredFromTheStart()
{
    constexpr std::uint32_t n = 44100;
    std::vector<float> ramp(2 * n);
    for (std::uint32_t i = 0; i < n; ++i)
        ramp[2 * i] = ramp[2 * i + 1] = static_cast<float>(i) / n;
    const engine::TakeLoop audio{{ramp.data(), n}, 0, static_cast<float>(n)};
    engine::GrainPitch g;
    double at = 20000;
    float l = 0, r = 0, most = 0;
    for (int i = 0; i < 700; ++i)
    {
        g.next(audio, at, i < 600 ? 1.0f : 1.06f, l, r);
        most = std::max(most, std::fabs(l - static_cast<float>(at) / n));
        at += 1;
    }
    CHECK(most < 0.01f);
}

// A change of speed bends the pitched grains' read heads and never jumps them: read from a ramp, the sound moves on
// by about a step a frame through the change, where a jump would be hundreds of frames.
void speedBend()
{
    constexpr std::uint32_t n = 441000;
    std::vector<float> ramp(2 * n);
    for (std::uint32_t i = 0; i < n; ++i)
        ramp[2 * i] = ramp[2 * i + 1] = static_cast<float>(i) / n;
    const engine::TakeLoop audio{{ramp.data(), n}, 0, static_cast<float>(n)};
    engine::GrainPitch g;
    double at = 0;
    float prev = -1, most = 0;
    for (int i = 0; i < 20000; ++i)
    {
        const float speed = i < 10300 ? 1.0f : 1.25f;
        float l, r;
        g.next(audio, at, engine::pitchRatio(12), l, r, speed);
        if (prev >= 0 && i > 3000)
            most = std::max(most, std::fabs(l - prev));
        prev = l;
        at += static_cast<double>(speed);
    }
    CHECK(most < 10.0f / n);
}
} // namespace

// HALF/DOUBLE: a quarter beat halved stays a quarter, START on its slices, and the set point comes back whole
void rescale()
{
    engine::TakeControls k;
    k.lengthQuarters = 1;
    k.start16 = 4; // the second quarter of 8 beats
    const auto half = engine::rescaleControls(k, 8, 4);
    CHECK(half.lengthQuarters == 1 && half.start16 == 0);
    CHECK(engine::rescaleControls(k, 8, 16) == (engine::TakeControls{0, 0, 0, 8, 2, 0, {}}));
    CHECK(engine::rescaleControls(k, 8, 8) == k);
    {
        // LEVEL turned at half count keeps a quarter-beat LENGTH as set, in its own count
        const engine::TakeControls q{0, 0, 0, 0, 1, 0, {}};
        auto level = engine::rescaleControls(q, 8, 4);
        level.level10 = -60;
        const auto kept = engine::keepControls(q, 8, level, 4);
        CHECK(kept.beats == 8 && kept.controls.lengthQuarters == 1 && kept.controls.level10 == -60);
        auto longer = level;
        longer.lengthQuarters = 2; // LENGTH turned: in the count now
        CHECK(engine::keepControls(q, 8, longer, 4).beats == 4);
    }
}

// Read straight, the grains follow: a shift that starts after a straight read plays sample for sample as one that ran
// through next() all along, at any grain phase and just after a shift came back to 0.
void followThenShift()
{
    constexpr std::uint32_t n = 44100;
    auto buf = sine(n, 441);
    for (std::uint32_t i = 0; i < n; ++i)
        buf[2 * i + 1] = std::sin(2 * kPi * 997 * static_cast<float>(i) / kRate);
    const engine::TakeLoop audio{{buf.data(), n}, 0, static_cast<float>(n)};
    for (const int before : {0, 7})
        for (const std::uint32_t plainFrames : {300u, 1024u, 1500u, 5000u})
            for (const int st : {12, -7})
            {
                engine::GrainPitch run, straight;
                std::uint32_t at = 0;
                float l, r, l2, r2;
                for (; at < 3000; ++at) // a shift first, then back to 0
                {
                    run.next(audio, at, engine::pitchRatio(before), l, r);
                    straight.next(audio, at, engine::pitchRatio(before), l2, r2);
                }
                for (const std::uint32_t until = at + 20000;
                     at < until && (run.ratio() != 1.0f || straight.ratio() != 1.0f); ++at) // back at 1 well before
                {
                    run.next(audio, at, 1.0f, l, r);
                    straight.next(audio, at, 1.0f, l2, r2);
                }
                CHECK(run.ratio() == 1.0f && straight.ratio() == 1.0f);
                for (std::uint32_t i = 0; i < plainFrames; ++i, ++at)
                {
                    run.next(audio, at, 1.0f, l, r);
                    CHECK(straight.plain(1.0f, 1.0f));
                    straight.follow(at, audio.loop, 1.0f);
                }
                bool same = true;
                for (std::uint32_t i = 0; i < 2048; ++i, ++at)
                {
                    run.next(audio, at % n, engine::pitchRatio(st), l, r);
                    straight.next(audio, at % n, engine::pitchRatio(st), l2, r2);
                    same = same && l == l2 && r == r2;
                }
                CHECK(same);
            }
}

// A round a fraction of a frame long, its end in a float just short of the double the take keeps: a place between
// the two is read at the round's start, by the unshifted read as by the grains at no shift.
void fractionalEnd()
{
    constexpr std::uint32_t n = 44100;
    auto buf = sine(n, 441);
    const double loop = 44099.86;
    const engine::TakeLoop round{{buf.data(), n}, 0, static_cast<float>(loop)};
    CHECK(static_cast<double>(round.loop) < loop);
    for (const double at : {static_cast<double>(round.loop), (static_cast<double>(round.loop) + loop) / 2})
    {
        float l, r, l2, r2, l3, r3;
        engine::GrainPitch::unshifted(round, at, l, r);
        round.read(static_cast<float>(at - static_cast<double>(round.loop)), l2, r2);
        engine::GrainPitch voice;
        voice.next(round, at, 1.0f, l3, r3);
        CHECK(l == l2 && r == r2 && l == l3 && r == r3);
    }
}

// Heard nowhere, its grains let go of where they were: a copy made then, as a jump makes, starts its grains where it
// plays next, not where the take was last heard.
void settledLetsGo()
{
    constexpr std::uint32_t n = 44100;
    std::vector<float> ramp(2 * n);
    for (std::uint32_t i = 0; i < n; ++i)
        ramp[2 * i] = ramp[2 * i + 1] = static_cast<float>(i);
    const engine::TakeLoop audio{{ramp.data(), n}, 0, static_cast<float>(n)};
    engine::GrainPitch g;
    float l, r;
    for (std::uint32_t at = 0; at < 4000; ++at)
        g.next(audio, at, engine::pitchRatio(5), l, r);
    g.settle(engine::pitchRatio(5), 3333);
    engine::GrainPitch copy = g;
    copy.next(audio, 30000, engine::pitchRatio(5), l, r);
    CHECK(std::fabs(l - 30000) < 1000);
    g.next(audio, 20000, engine::pitchRatio(5), l, r);
    CHECK(std::fabs(l - 20000) < 1000);
}

// SLICE: at the take's own tempo it sounds as REPITCH does. Slower, each slice starts on its marker at its own speed
// and SLICE GAP fills the rest: silence, the slice again, or the slice backward.
void slices()
{
    constexpr std::uint32_t n = 40000;
    std::vector<float> ramp(2 * n); // each frame's own place, to see where a frame was read
    for (std::uint32_t i = 0; i < n; ++i)
        ramp[2 * i] = ramp[2 * i + 1] = static_cast<float>(i);
    const engine::TakeLoop round{{ramp.data(), n}, 0, static_cast<float>(n)};
    const auto play = [&](double rate, engine::SliceGap gap, int frames, double moved = 0, double each = 10000)
    {
        engine::SlicePlace place;
        engine::GrainPitch pitch;
        const engine::TakeReader reader{round, n, moved, rate, each, gap, &place};
        double p = 0;
        reader.rebase(pitch, p);
        std::vector<float> out;
        for (int i = 0; i < frames; ++i)
        {
            float l, r;
            reader.readPlain(pitch, p, l, r);
            out.push_back(l);
            reader.step(pitch, p);
        }
        return out;
    };
    using G = engine::SliceGap;
    for (const G gap : {G::Silence, G::Loop, G::PingPong})
    {
        const auto same = play(1, gap, 3 * n);
        bool ok = true;
        for (std::size_t i = 0; i < same.size(); ++i)
            ok = ok && std::fabs(same[i] - static_cast<float>(i % n)) < 1;
        CHECK(ok);
        // Half the tempo: slices 20000 frames apart, each played at its own speed from its top
        const auto slow = play(0.5, gap, 4 * n);
        for (int k = 0; k < 8; ++k)
        {
            const auto at = static_cast<std::size_t>(k) * 20000;
            const auto top = static_cast<float>(k % 4 * 10000);
            CHECK(std::fabs(slow[at] - top) < 2); // whole from its first frame
            CHECK(std::fabs(slow[at + 100] - (top + 100)) < 2);
            CHECK(std::fabs(slow[at + 9000] - (top + 9000)) < 2);
        }
        // Twice the tempo: cut off by the next marker, which still starts at its top
        const auto fast = play(2, gap, n);
        for (int k = 0; k < 8; ++k)
            CHECK(std::fabs(fast[static_cast<std::size_t>(k) * 5000 + 100] - static_cast<float>(k % 4 * 10000 + 100)) <
                  2);
    }
    // The SLICE page draws what is heard, at any tempo. A PING-PONG turns a fade early each time.
    for (const G gap : {G::Silence, G::Loop, G::PingPong})
        for (const double rate : {0.3, 0.5, 0.8, 1.0, 1.7})
        {
            const auto heard = play(rate, gap, static_cast<int>(n / rate));
            const auto shown = static_cast<gui::home::TakeCell::SliceGap>(gap);
            bool ok = true;
            for (std::size_t i = 0; i < heard.size(); i += 97)
            {
                const float p = static_cast<float>(static_cast<double>(i) * rate), top = std::floor(p / 10000) * 10000;
                const auto s = gui::home::sliceSound(p - top, 10000, static_cast<float>(rate), shown);
                const float off = std::fabs(heard[i] - (s.silent ? 0 : top + s.at));
                const float into = std::fmod((p - top) / static_cast<float>(rate), 10000.0f);
                const bool fading = into > 10000.0f - 1.1f * engine::kSliceOut || into < 200 ||
                                    p - top > 10000 - 200 * static_cast<float>(rate);
                ok = ok && (fading || off < 6 * engine::kSliceFade);
            }
            CHECK(ok);
        }
    CHECK(play(0.5, G::Silence, 20000)[15000] == 0.0f);
    // Into a SILENCE gap a held sound goes smoothly, and its last frame is still its slice's own
    {
        auto held = ramp;
        std::fill(held.begin(), held.end(), 1.0f);
        const engine::TakeLoop flat{{held.data(), n}, 0, static_cast<float>(n)};
        for (const double rate : {0.5, 0.9, 0.97})
        {
            engine::SlicePlace place;
            engine::GrainPitch pitch;
            const engine::TakeReader reader{flat, n, 0, rate, 10000, G::Silence, &place};
            double p = 0;
            reader.rebase(pitch, p);
            float last = 1, most = 0, end = 1;
            for (int i = 0; i < 10200; ++i)
            {
                float l, r;
                reader.readPlain(pitch, p, l, r);
                if (i > 200 && i < 10000 / rate - 100)
                    most = std::max(most, last - l);
                if (i == 10001)
                    end = l;
                last = l;
                reader.step(pitch, p);
            }
            const double gone = 10000 / rate - 10000;
            CHECK(most > 0 && static_cast<double>(most) < 1.6 / std::min<double>(gone, engine::kSliceOut) && end == 0);
        }
    }
    CHECK(std::fabs(play(0.5, G::Loop, 20000)[15000] - 5000) < 4);
    CHECK(std::fabs(play(0.5, G::Loop, 20000)[10000]) < 4); // the repeat's top is whole too
    for (const double each : {1.0 * n, 2.0 * n})            // a slice as long as the round starts again with it
        for (const double rate : {0.7, 1.6})
        {
            const auto rounds = play(rate, G::Loop, static_cast<int>(3 * n / rate), 0, each);
            for (int k = 1; k < 3; ++k)
                CHECK(std::fabs(rounds[static_cast<std::size_t>(k * n / rate) + 100] - 100) < 3);
        }
    CHECK(std::fabs(play(0.5, G::PingPong, 20000)[15000] - 4872) < 4);
    CHECK(std::fabs(play(1, G::Loop, 200, -1000)[100] - 1100) < 2); // POSITION moves the audio under the markers
}

// SLICE coming back in the middle of a slice or its gap plays what it would have played there, had it never stopped
void sliceResumes()
{
    constexpr std::uint32_t n = 40000;
    std::vector<float> none(2 * n);
    const engine::TakeLoop round{{none.data(), n}, 0, static_cast<float>(n)};
    using G = engine::SliceGap;
    for (const G gap : {G::Silence, G::Loop, G::PingPong})
        for (const double rate : {0.23, 0.31, 0.5, 0.7, 1.0, 1.7})
            for (double from = 1100; from < n; from += 1370)
            {
                engine::SlicePlace a, b;
                engine::GrainPitch pitch;
                const engine::TakeReader steady{round, n, 0, rate, 10000, gap, &a};
                const engine::TakeReader back{round, n, 0, rate, 10000, gap, &b};
                double p = 0;
                steady.rebase(pitch, p);
                while (p < from)
                    steady.step(pitch, p);
                double q = p;
                back.rebase(pitch, q);
                bool same = true;
                for (int i = 0; i < 6000; ++i) // each turn is on a whole frame, so they may be a few apart
                {
                    steady.step(pitch, p);
                    back.step(pitch, q);
                    if (i > 200 && a.fadeLeft == 0 && b.fadeLeft == 0)
                        same = same && a.silent == b.silent && (a.silent || std::fabs(a.at - b.at) < 8);
                }
                CHECK(same);
            }
}

// SLICE with PITCH: a slice's hit is on its marker, whatever the shift
// A groove: every slice plays what its rules say, whole and on its marker, at the take's own speed and the master's
void grooves()
{
    constexpr int kEach = 5000, kSlices = 16, kFrames = kEach * kSlices;
    std::vector<float> audio(kFrames * 2);
    for (int i = 0; i < kFrames; ++i) // a ramp over the take: what plays says where it was read
        audio[static_cast<std::size_t>(2 * i)] = audio[static_cast<std::size_t>(2 * i + 1)] =
            static_cast<float>(i) / kFrames;
    const engine::TakeLoop round{{audio.data(), kFrames}, 0, static_cast<float>(kFrames)};
    for (const double rate : {1.0, 0.8, 1.25})
        for (const bool own : {false, true})
            for (int row = 0; row < engine::kGrooveRows; ++row)
            {
                const engine::Groove g = engine::toggled({}, row, 4);
                engine::SlicePlace place;
                engine::GrainPitch pitch;
                const engine::TakeReader reader{round,  kFrames,          0, rate, kEach, engine::SliceGap::Silence,
                                                &place, own ? 1.0 : rate, 4, g};
                const double speed = own ? 1.0 : rate;
                double p = 0;
                reader.rebase(pitch, p);
                int wrong = 0;
                for (int i = 0; i < static_cast<int>(kFrames / rate) - 200; ++i)
                {
                    float l = 0, r = 0;
                    reader.readPlain(pitch, p, l, r);
                    const int slice = static_cast<int>(p / kEach);
                    const engine::SliceStep s = engine::sliceStep(g, slice, kSlices, 4);
                    const double part = static_cast<double>(kEach) / s.parts;
                    const double into = std::fmod(p - slice * static_cast<double>(kEach), part) / rate; // in frames
                    const double lasts = std::min(part / rate, part / speed);
                    // Away from the crossfades: the frame of the take that plays, or silence
                    const bool quiet = engine::sliceStep(g, (slice + 1) % kSlices, kSlices, 4).silent || own;
                    if (into > 4 && (into < lasts - (quiet ? engine::kSliceOut : 0) - engine::kSliceFade - 4))
                    {
                        const double top = s.from * static_cast<double>(kEach);
                        const double at =
                            s.back
                                ? top + std::min(part - engine::kSliceFade * speed, part / rate * speed) - into * speed
                                : top + into * speed;
                        const double want = s.silent ? 0 : at / kFrames;
                        wrong += std::fabs(static_cast<double>(l) - want) > 3.0 / kFrames ? 1 : 0;
                    }
                    reader.step(pitch, p);
                }
                if (wrong != 0)
                    std::printf("groove row %d, rate %.2f, own %d: %d frames wrong\n", row, rate, own ? 1 : 0, wrong);
                CHECK(wrong == 0);
            }
}

// STEP apart from MARKER: what the groove leaves alone plays in the warp's slices, and what it changes plays its step's
// audio, cut at the markers where the step is longer than a slice
void stepsApartFromSlices()
{
    constexpr int kFrames = 80000, kBeat = 20000;
    std::vector<float> audio(kFrames * 2);
    for (int i = 0; i < kFrames; ++i)
        audio[static_cast<std::size_t>(2 * i)] = audio[static_cast<std::size_t>(2 * i + 1)] =
            static_cast<float>(i) / kFrames;
    const engine::TakeLoop round{{audio.data(), kFrames}, 0, static_cast<float>(kFrames)};
    for (const auto& [slice, step] : {std::pair{10000, 5000}, {20000, 5000}, {5000, 10000}, {5000, 20000}})
        for (const double rate : {1.0, 0.8, 1.25})
            for (int row = 0; row <= engine::kGrooveRows; ++row) // the last with no groove
            {
                const engine::Groove g = row < engine::kGrooveRows ? engine::toggled({}, row, 3) : engine::Groove{};
                const int count = kFrames / step, perBeat = kBeat / step;
                engine::SlicePlace place;
                engine::GrainPitch pitch;
                const engine::TakeReader reader{
                    round,  kFrames, 0,       rate, static_cast<double>(slice), engine::SliceGap::Silence,
                    &place, 1,       perBeat, g,    static_cast<double>(step)};
                double p = 0;
                reader.rebase(pitch, p);
                int wrong = 0, checked = 0;
                for (int i = 0; i < static_cast<int>(2 * kFrames / rate) - 200; ++i)
                {
                    float l = 0, r = 0;
                    reader.readPlain(pitch, p, l, r);
                    const int number = static_cast<int>(p / step);
                    const engine::SliceStep s = engine::sliceStep(g, number, count, perBeat);
                    const bool changed = s != engine::SliceStep{number};
                    const double part = static_cast<double>(step) / s.parts;
                    const double each = changed ? std::min<double>(part, slice) : slice;
                    const double top = changed ? number * static_cast<double>(step) : 0;
                    const double start = top + std::floor((p - top) / each) * each;
                    const double into = (p - start) / rate, stepInto = (p - number * static_cast<double>(step)) / rate;
                    // Away from the crossfades and from the silence of a gap
                    const double room = engine::kSliceOut + engine::kSliceFade + 4;
                    const double left = std::min((number + 1.0) * step, start + each) - p;
                    if (into > 8 && stepInto > 8 && left / rate > room && each - into > room)
                    {
                        const double inPart = std::fmod(start - top, part); // the slice inside its part
                        const double plays = std::min(each - engine::kSliceFade, each / rate);
                        const double at = ! changed ? start + into
                                          : s.back
                                              ? s.from * static_cast<double>(step) + part - inPart - each + plays - into
                                              : s.from * static_cast<double>(step) + inPart + into;
                        const double want = s.silent ? 0 : at / kFrames;
                        ++checked;
                        wrong += std::fabs(static_cast<double>(l) - want) > 3.0 / kFrames ? 1 : 0;
                    }
                    reader.step(pitch, p);
                }
                if (wrong != 0)
                    std::printf("slice %d, step %d, row %d, rate %.2f: %d of %d frames wrong\n", slice, step, row, rate,
                                wrong, checked);
                CHECK(wrong == 0 && checked > kFrames / 4);
            }
}

// With no groove, a step's end inside a slice changes nothing: the same frames as with no steps at all
void stepsAloneAreNotHeard()
{
    constexpr int kFrames = 80000;
    std::vector<float> audio(kFrames * 2);
    for (int i = 0; i < kFrames * 2; ++i)
        audio[static_cast<std::size_t>(i)] = std::sin(static_cast<float>(i) * 0.013f);
    const engine::TakeLoop round{{audio.data(), kFrames}, 0, static_cast<float>(kFrames)};
    for (const double step : {5000.0, 10000.0, 20000.0})
        for (const auto gap : {engine::SliceGap::Silence, engine::SliceGap::Loop, engine::SliceGap::PingPong})
            for (const double rate : {0.7, 1.0, 1.3})
            {
                engine::SlicePlace a, b;
                engine::GrainPitch pitchA, pitchB;
                const engine::TakeReader plain{round, kFrames, 0, rate, 20000, gap, &a};
                const engine::TakeReader stepped{round, kFrames, 0, rate, 20000, gap, &b, 1, 4, {}, step};
                double p = 0, q = 0;
                plain.rebase(pitchA, p);
                stepped.rebase(pitchB, q);
                bool same = true;
                for (int i = 0; i < 3 * kFrames; ++i)
                {
                    float l = 0, r = 0, m = 0, n = 0;
                    plain.read(pitchA, p, 1.2f, l, r);
                    stepped.read(pitchB, q, 1.2f, m, n);
                    same = same && std::fabs(l - m) < 1e-6f && std::fabs(r - n) < 1e-6f;
                    plain.step(pitchA, p);
                    stepped.step(pitchB, q);
                }
                CHECK(same);
            }
}

// A slice played backward starts at its end: the hit of the slice after it, or of the round's top, stays out
void backwardKeepsTheNextHitOut()
{
    constexpr int kEach = 5000, kFrames = kEach * 4;
    for (const auto& [pick, back, hit] : {std::array{1, 3, 0}, std::array{3, 1, 2}})
        for (const double rate : {1.0, 0.8, 1.25})
            for (const bool own : {false, true})
            {
                std::vector<float> audio(kFrames * 2);
                for (int i = 0; i < 200 * 2; ++i)
                    audio[static_cast<std::size_t>(hit * kEach * 2 + i)] = 1;
                const engine::TakeLoop round{{audio.data(), kFrames}, 0, static_cast<float>(kFrames)};
                engine::SlicePlace place;
                engine::GrainPitch pitch;
                const engine::Groove g = engine::toggled({}, static_cast<int>(engine::GrooveRow::Reverse), pick);
                const engine::TakeReader reader{round,  kFrames,          0, rate, kEach, engine::SliceGap::Silence,
                                                &place, own ? 1.0 : rate, 1, g};
                double p = (back - 0.5) * kEach;
                reader.rebase(pitch, p);
                float most = 0;
                while (p < (back + 0.5) * kEach)
                {
                    float l = 0, r = 0;
                    reader.readPlain(pitch, p, l, r);
                    most = std::max(most, std::fabs(l));
                    reader.step(pitch, p);
                }
                CHECK(most < 1.0f / engine::kSliceFade); // a part of a frame, as its fade in starts
            }
}

// A groove changed in a roll starts with the next slice
void rollsPlayToTheirEnd()
{
    constexpr int kEach = 4800, kFrames = kEach * 4;
    std::vector<float> audio(kFrames * 2);
    const engine::TakeLoop round{{audio.data(), kFrames}, 0, static_cast<float>(kFrames)};
    engine::SlicePlace place;
    engine::GrainPitch pitch;
    engine::TakeReader reader{round, kFrames, 0, 1, kEach, engine::SliceGap::Silence, &place, 1, 1, {{0, 2, 0, 0}, 0}};
    double p = 2.5 * kEach;
    reader.rebase(pitch, p);
    const auto to = [&](double slice)
    {
        while (std::fabs(p - slice * kEach) > 0.5)
            reader.step(pitch, p);
    };
    to(3.3);
    CHECK(place.length == kEach / 4.0 && place.start == 3.25 * kEach);
    reader.groove = {};
    to(3.6);
    CHECK(place.length == kEach / 4.0 && place.start == 3.5 * kEach);
    to(0.5);
    CHECK(place.length == kEach && place.start == 0);
    to(3.5); // off, then on in the middle of a slice
    reader.groove = {{0, 2, 0, 0}, 0};
    to(3.9);
    CHECK(place.length == kEach);
}

void sliceHitWithPitch()
{
    constexpr std::uint32_t n = 40000;
    std::vector<float> click(2 * n);
    click[2 * 10000] = click[2 * 10000 + 1] = 1;
    const engine::TakeLoop round{{click.data(), n}, 0, static_cast<float>(n)};
    for (const float ratio : {0.5f, 1.5f, 2.0f, 3.9f})
    {
        engine::SlicePlace place;
        engine::GrainPitch pitch;
        const engine::TakeReader reader{round, n, 0, 0.5, 10000, engine::SliceGap::Silence, &place};
        double p = 0;
        reader.rebase(pitch, p);
        int hit = -1;
        float most = 0;
        for (int i = 0; i < 24000; ++i)
        {
            float l, r;
            reader.read(pitch, p, ratio, l, r);
            if (std::fabs(l) > most)
            {
                most = std::fabs(l);
                hit = i;
            }
            reader.step(pitch, p);
        }
        CHECK(std::abs(hit - 20000) <= 8);
    }
}

// Read backward, a PING-PONG gap an octave up is held to the band as the same read forward is
void bandLimitBackward()
{
    constexpr std::uint32_t n = 44100;
    auto buf = sine(n, 18000.0f);
    const engine::TakeLoop audio{{buf.data(), n}, 0, static_cast<float>(n)};
    engine::GrainPitch g;
    double at = 0, power = 0;
    for (int i = 0; i < 16384; ++i)
    {
        float l, r;
        g.next(audio, at, 2.0f, l, r, -1.0f);
        at = at < 1 ? at - 1 + n : at - 1;
        if (i >= 4096)
            power += static_cast<double>(l) * static_cast<double>(l);
    }
    CHECK(std::sqrt(power / (16384 - 4096)) < 0.1);
}

// Around a round of any size in one go, a damaged one of nearly nothing included: the audio thread never counts it out
void aroundAnyRound()
{
    CHECK(engine::wrapAround(-1, 10) == 9 && engine::wrapAround(10, 10) == 0 && engine::wrapAround(25, 10) == 5);
    const double in = engine::wrapAround(1e6, 1e-9);
    CHECK(in >= 0 && in < 1e-9);
    CHECK(engine::wrapAround(-1e-20, 10) < 10);
}

int main()
{
    aroundAnyRound();
    sliceResumes();
    sliceHitWithPitch();
    grooves();
    stepsApartFromSlices();
    stepsAloneAreNotHeard();
    backwardKeepsTheNextHitOut();
    rollsPlayToTheirEnd();
    bandLimitBackward();
    rescale();
    pitch();
    shortRound();
    filter();
    knobs();
    setLength();
    bandLimit();
    bandLimitFaster();
    bandLimitFades();
    anchoredFromTheStart();
    followThenShift();
    fractionalEnd();
    settledLetsGo();
    slices();
    speedBend();
    cost();
    if (failures == 0)
        std::printf("take voice: all passed\n");
    return failures == 0 ? 0 : 1;
}
