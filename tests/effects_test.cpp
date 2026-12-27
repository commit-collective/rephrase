// The effects (engine/Effects.h): the times they keep to the beat, what stays of them once off, that they rest when
// there is nothing to do, and that no knob makes one blow up.
#include "engine/Effects.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <random>
#include <vector>

using namespace engine;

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

constexpr double kRate = 44100;
constexpr int kBeat = 22050; // 120 BPM

struct Bench
{
    // What an earlier effect left in the memory must never be heard
    Bench() : memory(kFxLineFloats, 1e3f) { unit.attach(memory.data()); }
    // Plays `in`, the same on both sides, in periods of 128 frames. The left side comes back.
    std::vector<float> play(const std::vector<float>& in)
    {
        std::vector<float> l = in, r = in;
        for (std::size_t at = 0; at < l.size(); at += 128)
        {
            const int n = static_cast<int>(std::min<std::size_t>(128, l.size() - at));
            unit.process(l.data() + at, r.data() + at, n, {static_cast<double>(frame) / beat, 1.0 / beat}, kRate);
            frame += n;
        }
        return l;
    }
    std::vector<float> memory;
    FxUnit unit;
    std::int64_t frame = 0;
    double beat = kBeat;
};

float peak(const std::vector<float>& x, std::size_t from = 0, std::size_t to = SIZE_MAX)
{
    float p = 0;
    for (std::size_t i = from; i < std::min(to, x.size()); ++i)
        p = std::max(p, std::isfinite(x[i]) ? std::fabs(x[i]) : 1e9f);
    return p;
}
std::vector<float> tone(std::size_t frames, float level = 0.5f)
{
    std::vector<float> x(frames);
    for (std::size_t i = 0; i < frames; ++i)
        x[i] = level * std::sin(static_cast<float>(i % 441) * 6.2831853f / 441.0f * 3.0f);
    return x;
}
std::vector<float> noise(std::size_t frames, unsigned seed)
{
    std::minstd_rand rng(seed);
    std::uniform_real_distribution<float> d(-0.9f, 0.9f);
    std::vector<float> x(frames);
    for (auto& s : x)
        s = d(rng);
    return x;
}
FxSlot with(FxType type, std::array<int, kFxKnobs> v)
{
    FxSlot s;
    s.type = type;
    for (std::size_t k = 0; k < v.size(); ++k)
        s.value[k] = static_cast<std::int16_t>(v[k]);
    return s;
}

void echo()
{
    Bench b;
    b.unit.set(with(FxType::Echo, {3, 50, 0, 0, 50})); // half a beat, half back, both whole
    (void)b.play(std::vector<float>(1000));
    std::vector<float> in(3 * kBeat);
    in[0] = 0.5f;
    const auto out = b.play(in);
    CHECK(std::fabs(out[0] - 0.5f) < 1e-3f);
    const std::size_t half = kBeat / 2;
    const float first = peak(out, half - 2, half + 2), second = peak(out, 2 * half - 2, 2 * half + 2);
    CHECK(first > 0.4f && second > 0.4f * first && second < 0.6f * first);
    CHECK(peak(out, 10, half - 10) < 0.01f);

    // Off: what comes in passes as it is, what was in the echo rings out, and then it costs nothing
    (void)b.play(tone(kBeat));
    b.unit.set(with(FxType::Echo, {3, 50, 0, 0, 50}), false);
    (void)b.play(std::vector<float>(1024));
    CHECK(peak(b.play(std::vector<float>(kBeat))) > 0.1f);
    for (int i = 0; i < 20; ++i)
        (void)b.play(tone(kBeat));
    CHECK(b.unit.idle());
    CHECK(b.play(tone(kBeat)) == tone(kBeat));
}

void reverb()
{
    Bench b;
    b.unit.set(freshFx(FxType::Reverb));
    std::vector<float> in(4 * kBeat);
    std::copy_n(noise(2000, 1).begin(), 2000, in.begin());
    const auto out = b.play(in);
    const float early = peak(out, 4000, 12000), late = peak(out, 70000);
    CHECK(early > 0.01f && early < 1.0f && late < 0.3f * early);
    for (int i = 0; i < 8; ++i)
        (void)b.play(std::vector<float>(2 * kBeat));
    CHECK(b.unit.idle());
    // Alone, on a steady noise, it is quieter than what came in at any DECAY, and all of them are within 6 dB
    const auto level = [](const std::vector<float>& x)
    {
        double sum = 0;
        for (std::size_t i = x.size() / 2; i < x.size(); ++i)
            sum += static_cast<double>(x[i]) * static_cast<double>(x[i]);
        return std::sqrt(sum / static_cast<double>(x.size() - x.size() / 2));
    };
    const auto steady = noise(32 * kBeat, 3);
    double least = 1e9, most = 0;
    for (const int decay : {10, 50, 100})
    {
        Bench full;
        full.unit.set(with(FxType::Reverb, {decay, 0, 10, 100, 100}));
        const double now = level(full.play(steady)) / level(steady);
        least = std::min(least, now);
        most = std::max(most, now);
    }
    CHECK(least > 0.2 && most < 1.0 && most < 2.0 * least);
    // And it leaves the lows out. This tone is at 50 Hz
    Bench low;
    low.unit.set(with(FxType::Reverb, {50, 0, 10, 100, 100}));
    std::vector<float> hum(16 * kBeat);
    for (std::size_t i = 0; i < hum.size(); ++i)
        hum[i] = 0.5f * std::sin(static_cast<float>(i % 882) * 6.2831853f / 882.0f);
    CHECK(level(low.play(hum)) < 0.1 * level(hum));
    // Its high-pass has no resonance: no tone comes out louder than it went in, and from an octave up they come out
    // whole
    for (const int length : {882, 441, 294, 220, 147, 88, 44})
    {
        fx::HighPass cut;
        cut.set(shape::kReverbLowHz, 1, 44100);
        std::vector<float> wave(44100), passed;
        for (std::size_t i = 0; i < wave.size(); ++i)
            wave[i] = std::sin(static_cast<float>(i % static_cast<std::size_t>(length)) * 6.2831853f /
                               static_cast<float>(length));
        for (const float x : wave)
            passed.push_back(cut.run(x));
        const double kept = level(passed) / level(wave);
        CHECK(kept < 1.001 && (length > 147 || kept > 0.97));
    }
}

void repeat()
{
    Bench b;
    const auto in = noise(8 * kBeat, 7);
    const auto cut = [&](int from, int to) { return std::vector<float>(in.begin() + from, in.begin() + to); };
    b.unit.set(freshFx(FxType::Repeat), false);
    const int on = 2 * kBeat - 2 * kBeat % 128, off = on + 2 * kBeat - 2 * kBeat % 128;
    CHECK(b.play(cut(0, on)) == cut(0, on)); // only listens
    b.unit.set(freshFx(FxType::Repeat), true);
    const auto held = b.play(cut(on, off));
    const int size = static_cast<int>(kBeat / 4.0 + 0.5);
    int wrong = 0;
    for (int i = 400; i < static_cast<int>(held.size()); ++i)
        if (i % size < size - 100)
            wrong += std::fabs(held[static_cast<std::size_t>(i)] - in[static_cast<std::size_t>(on - size + i % size)]) >
                     1e-5f;
    CHECK(wrong == 0);
    b.unit.set(freshFx(FxType::Repeat), false);
    const auto back = b.play(cut(off, off + kBeat)); // in phase: the set went on underneath
    CHECK(std::equal(back.begin() + 512, back.end(), in.begin() + off + 512));
}

// A held repeat stays as long as the beat says at another tempo, and a SIZE longer than what it holds is halved
void repeatFollows()
{
    // The frames after which `x` says the same again, away from the seams
    const auto roundOf = [](const std::vector<float>& x, int from, std::initializer_list<int> sizes)
    {
        int best = 0;
        float least = 1e9f;
        for (const int size : sizes)
        {
            float sum = 0;
            for (int i = from; i < from + 4000; ++i)
                sum += std::fabs(x[static_cast<std::size_t>(i)] - x[static_cast<std::size_t>(i + size)]);
            if (sum < least)
            {
                least = sum;
                best = size;
            }
        }
        return best;
    };
    Bench b;
    const int quarter = 5513, slower = 6064; // of 22050 frames and of 24255
    b.unit.set(freshFx(FxType::Repeat), false);
    (void)b.play(noise(2 * kBeat, 3));
    b.unit.set(freshFx(FxType::Repeat), true);
    CHECK(roundOf(b.play(noise(kBeat, 4)), 1000, {quarter, slower}) == quarter);
    b.beat = kBeat * 1.1;
    CHECK(roundOf(b.play(noise(kBeat, 5)), 1000, {quarter, slower}) == slower);

    Bench s;
    s.unit.set(freshFx(FxType::Repeat), false);
    (void)s.play(noise(kBeat * 6 / 10, 6)); // a little over half a beat
    s.unit.set(freshFx(FxType::Repeat), true);
    (void)s.play(noise(kBeat, 7));
    auto one = freshFx(FxType::Repeat);
    while (fxBeats(one) < 1.0)
        ++one.value[0];
    s.unit.set(one, true);
    const auto held = s.play(noise(2 * kBeat, 8));
    float off = 0; // half a beat of it, twice
    for (int i = 1000; i < 9000; ++i)
        off =
            std::max(off, std::fabs(held[static_cast<std::size_t>(i)] - held[static_cast<std::size_t>(i + kBeat / 2)]));
    float quarters = 0;
    for (int i = 1000; i < 4000; ++i)
        quarters = std::max(quarters,
                            std::fabs(held[static_cast<std::size_t>(i)] - held[static_cast<std::size_t>(i + quarter)]));
    CHECK(off < 1e-4f && quarters > 0.1f);
}

// The hit that ends a silence goes into a new echo whole
void firstHit()
{
    Bench b;
    (void)b.play(std::vector<float>(1024));
    b.unit.set(with(FxType::Echo, {3, 50, 0, 0, 50}));
    std::vector<float> in(kBeat);
    in[0] = 0.5f;
    CHECK(peak(b.play(in), kBeat / 2 - 2, kBeat / 2 + 2) > 0.4f);
}

void wash()
{
    // At 0 nothing changes, and it rests
    Bench none;
    none.unit.set(with(FxType::Wash, {700, 50, 60, 0, 0}));
    const auto x = tone(kBeat);
    CHECK(none.play(x) == x);
    // Full, the lows are a fifth of what they were at most. This tone is at 50 Hz
    Bench b;
    b.unit.set(with(FxType::Wash, {700, 50, 60, 0, 100}));
    std::vector<float> low(4 * kBeat);
    for (std::size_t i = 0; i < low.size(); ++i)
        low[i] = 0.5f * std::sin(static_cast<float>(i % 882) * 6.2831853f / 882.0f);
    CHECK(peak(b.play(low), kBeat) < 0.1f);
    // Hits stay about as loud, all the way up
    for (const int amount : {25, 50, 100})
    {
        Bench full;
        full.unit.set(with(FxType::Wash, {700, 50, 60, 0, amount}));
        auto in = noise(8 * kBeat, 9);
        for (std::size_t i = 0; i < in.size(); ++i)
            in[i] *= std::exp(-static_cast<float>(i % (kBeat / 2)) / 2000.0f);
        const auto out = full.play(in);
        double was = 0, is = 0;
        for (std::size_t i = 4 * kBeat; i < in.size(); ++i)
        {
            was += static_cast<double>(in[i]) * static_cast<double>(in[i]);
            is += static_cast<double>(out[i]) * static_cast<double>(out[i]);
        }
        CHECK(is > 0.45 * was && is < 2.5 * was);
    }
    // The more of it, the longer it rings: what is left two seconds after a burst
    float left = 0;
    for (const int amount : {25, 60, 100})
    {
        Bench ring;
        ring.unit.set(with(FxType::Wash, {700, 50, 60, 0, amount}));
        ring.play(noise(kBeat, 9));
        const float now = peak(ring.play(std::vector<float>(5 * kBeat)), 4 * kBeat);
        CHECK(amount == 25 ? now < 0.001f : now > 2.0f * left);
        left = std::max(now, 0.001f);
    }
    // The knobs say where it ends up: CUT how far the lows go, RESONANCE how much that place stands out, DECAY how long
    // the hall rings
    const auto heard = [](FxSlot s, int hz)
    {
        Bench at;
        at.unit.set(s);
        std::vector<float> in(4 * kBeat);
        for (std::size_t i = 0; i < in.size(); ++i)
            in[i] = 0.5f * std::sin(static_cast<float>(i % 44100) * 6.2831853f * static_cast<float>(hz) / 44100.0f);
        return peak(at.play(in), kBeat);
    };
    CHECK(heard(with(FxType::Wash, {200, 50, 2, 0, 100}), 400) >
          3 * heard(with(FxType::Wash, {2000, 50, 2, 0, 100}), 400));
    CHECK(heard(with(FxType::Wash, {700, 100, 2, 0, 100}), 750) >
          1.5f * heard(with(FxType::Wash, {700, 0, 2, 0, 100}), 750));
    Bench brief;
    brief.unit.set(with(FxType::Wash, {700, 50, 2, 0, 100}));
    brief.play(noise(kBeat, 9));
    CHECK(peak(brief.play(std::vector<float>(5 * kBeat)), 4 * kBeat) < 0.25f * left);
    // What is above them washes on once it is off, what comes in is whole, and in the end it rests
    b.play(noise(4 * kBeat, 9));
    b.unit.set(with(FxType::Wash, {700, 50, 60, 0, 100}), false);
    const std::vector<float> silence(kBeat);
    CHECK(peak(b.play(silence)) > 0.03f);
    for (int i = 0; i < 60; ++i)
        b.play(silence);
    CHECK(b.play(x) == x);
}

void cut()
{
    // An effect that is cut leaves nothing after a few milliseconds, with no click, and can start again
    for (const auto type : {FxType::Echo, FxType::Reverb, FxType::Repeat, FxType::Ducker, FxType::Wash})
    {
        Bench b;
        auto s = freshFx(type);
        s.value[kFxAmount] = 100;
        b.unit.set(s);
        const auto x = tone(4 * kBeat);
        const auto before = b.play(x);
        b.unit.set(s, false);
        b.unit.cut();
        const auto y = b.play(x);
        float step = std::fabs(y[0] - before.back()), off = 0;
        for (std::size_t i = 1; i < 1000; ++i)
            step = std::max(step, std::fabs(y[i] - y[i - 1]));
        for (std::size_t i = 256; i < y.size(); ++i)
            off = std::max(off, std::fabs(y[i] - x[i]));
        CHECK(off == 0 && step < 0.1f);
        b.unit.set(s);
        const auto again = b.play(x);
        CHECK(peak(again) > 0 && again != x);
    }
}

void ducker()
{
    Bench b;
    b.unit.set(with(FxType::Ducker, {2, 5, 60, 0, 100})); // each beat, all the way
    const auto out = b.play(std::vector<float>(4 * kBeat, 0.5f));
    for (int beat = 1; beat < 4; ++beat)
    {
        const auto at = static_cast<std::size_t>(beat * kBeat);
        CHECK(peak(out, at, at + 100) < 0.01f); // out of the way from the beat's first sample
        CHECK(std::fabs(out[at - 400] - 0.5f) < 1e-3f);
        CHECK(out[at + kBeat / 4] > 0.1f && out[at + kBeat / 4] < 0.4f);
    }
}

void flatAndClickless()
{
    // At rest an equaliser changes nothing, and no amount is nothing at all
    Bench eq;
    eq.unit.set(freshFx(FxType::Eq));
    const auto x = tone(kBeat);
    const auto y = eq.play(x);
    float off = 0;
    for (std::size_t i = 0; i < x.size(); ++i)
        off = std::max(off, std::fabs(x[i] - y[i]));
    CHECK(off < 1e-4f);
    // Changing the effect under a tone makes no step much larger than the tone's own
    Bench b;
    const std::size_t frames = kBeat;
    float step = 0, last = 0;
    std::size_t at = 0;
    for (int round = 0; round < 2; ++round)
        for (const auto type : {FxType::Echo, FxType::None, FxType::Reverb, FxType::Ducker, FxType::Eq, FxType::Chorus,
                                FxType::Flanger, FxType::Phaser, FxType::Compressor, FxType::Wash})
        {
            b.unit.set(freshFx(type));
            for (const float s : b.play(tone(frames)))
            {
                if (at++ > 0)
                    step = std::max(step, std::fabs(s - last));
                last = s;
            }
        }
    CHECK(step < 0.1f); // the tone's own is 0.021
}

void nothingBlowsUp()
{
    std::minstd_rand rng(3);
    const auto in = noise(kBeat, 5);
    for (int t = 1; t < static_cast<int>(FxType::Count); ++t)
    {
        const auto type = static_cast<FxType>(t);
        Bench b;
        float most = 0;
        for (int round = 0; round < 24; ++round)
        {
            FxSlot s;
            s.type = type;
            for (std::size_t k = 0; k < s.value.size(); ++k)
            {
                const auto& p = fxDef(type).params[k];
                const int way = static_cast<int>(rng() % 3);
                s.value[k] = static_cast<std::int16_t>(way == 0   ? p.min
                                                       : way == 1 ? p.max
                                                                  : p.min + static_cast<int>(rng() % 1000) %
                                                                                (p.max - p.min + 1));
            }
            CHECK(fittedFx(s) == s);
            b.unit.set(s, type != FxType::Repeat || round % 2 == 1);
            most = std::max(most, peak(b.play(in)));
        }
        if (most > 12.0f)
            std::printf("%s peaks at %.1f\n", fxDef(type).name, static_cast<double>(most));
        CHECK(most < 12.0f);
    }
    // Knobs out of their range are kept to it
    const FxSlot wild = with(FxType::Echo, {99, -7, 300, 101, 1000});
    CHECK(fittedFx(wild) == with(FxType::Echo, {6, 0, 50, 100, 100}));
    CHECK(fittedFx(with(static_cast<FxType>(200), {1, 2, 3, 4, 5})) == FxSlot{});
}

void slowTempo()
{
    Bench b;
    b.unit.set(with(FxType::Echo, {6, 0, 0, 0, 100}));
    std::vector<float> l(60000), r(60000);
    b.unit.process(l.data(), r.data(), 1000, {0, 1.0 / 88200}, kRate);
    l[0] = r[0] = 0.5f;
    b.unit.process(l.data(), r.data(), 60000, {0, 1.0 / 88200}, kRate); // 30 BPM: a beat is halved to fit
    CHECK(peak(l, 44098, 44102) > 0.3f);
}

void cost()
{
    const auto in = noise(static_cast<std::size_t>(kRate), 9);
    std::printf("effects, us for a second of sound on this computer:");
    for (int t = 1; t < static_cast<int>(FxType::Count); ++t)
    {
        Bench b;
        b.unit.set(freshFx(static_cast<FxType>(t)));
        (void)b.play(in);
        const auto t0 = std::chrono::steady_clock::now();
        (void)b.play(in);
        const auto us =
            std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - t0).count();
        std::printf(" %s %lld", fxDef(static_cast<FxType>(t)).name, static_cast<long long>(us));
    }
    std::printf("\n");
}
} // namespace

int main()
{
    echo();
    reverb();
    repeat();
    repeatFollows();
    firstHit();
    wash();
    cut();
    ducker();
    flatAndClickless();
    nothingBlowsUp();
    slowTempo();
    cost();
    std::printf("effects: %d failed\n", failures);
    return failures == 0 ? 0 : 1;
}
