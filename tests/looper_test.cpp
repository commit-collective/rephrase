// MAIN's loop (engine/Looper.h). MAIN is a ramp here, so every frame heard says which frame of MAIN it is.
#include "engine/Looper.h"

#include <cassert>
#include <cmath>
#include <cstdio>
#include <vector>

namespace
{
using engine::LoopSpec;
constexpr int kBeat = 24000; // frames, 120 BPM at 48 kHz
constexpr int kUnit = kBeat / engine::kLoopUnitsPerBeat;
constexpr int kPeriod = 64;
constexpr float kStep = 1.0f / (1 << 22); // exact in a float up to 4 million frames either way

struct Rig
{
    std::vector<float> a, b, heard;
    engine::Looper looper;
    double beatFrames = kBeat, beat = 0;
    long frame = 0;
    bool on = true;           // not paused
    long landing = INT64_MAX; // the frame land() comes at

    explicit Rig(int beats = engine::Looper::kBeats) : a(2u * kBeat * beats), b(a.size())
    {
        looper.attach(a.data(), b.data(), a.size() / 2);
    }
    void run(long frames)
    {
        while (frames > 0)
        {
            const int n = static_cast<int>(std::min<long>(frames, kPeriod));
            float l[kPeriod], r[kPeriod];
            for (int i = 0; i < n; ++i)
                l[i] = static_cast<float>(frame + i) * kStep, r[i] = -l[i];
            looper.process(l, r, n, {std::fmod(beat, 4.0), 1.0 / beatFrames}, on, landing - frame);
            for (int i = 0; i < n; ++i)
            {
                assert(std::fabs(l[i] + r[i]) < 1e-5f);
                heard.push_back(l[i] / kStep);
            }
            frame += n;
            beat += n / beatFrames;
            frames -= n;
        }
    }
    void beats(double n) { run(std::lround(n * beatFrames)); }
    LoopSpec spec() const { return looper.state().spec; }
    // The frame of MAIN heard at frame f
    double at(long f) const { return static_cast<double>(heard[static_cast<std::size_t>(f)]); }
    void same(long f, long source, double off = 1.0) const
    {
        if (std::fabs(at(f) - static_cast<double>(source)) > off)
        {
            std::fprintf(stderr, "frame %ld plays %.1f, not %ld\n", f, at(f), source);
            assert(false);
        }
    }
};
constexpr int kBar = engine::kLoopBarUnits;
constexpr LoopSpec beats(int from, int count)
{
    return {count * engine::kLoopUnitsPerBeat, from * engine::kLoopUnitsPerBeat};
}

// The bar that just played, in time from the press, whole at its seam, and MAIN in time after it
void test_bar()
{
    Rig r;
    r.beats(8);
    r.beats(1.5);
    r.looper.last(kBar);
    r.beats(10);
    const long press = kBeat * 19 / 2;
    for (long f = press + 200; f < press + 10 * kBeat - 200; f += 997)
        if (f % (4 * kBeat) < 4 * kBeat - 128) // the last frames give way to the next time round
            r.same(f, 4 * kBeat + f % (4 * kBeat));
    r.same(12 * kBeat, 4 * kBeat);
    r.same(12 * kBeat + 1, 4 * kBeat + 1);
    r.same(12 * kBeat - 129, 8 * kBeat - 129);
    const auto s = r.looper.state();
    assert(s.spec == beats(4, 4) && ! s.waits && std::fabs(s.beat - 3.5f) < 0.01f);
    r.looper.set({});
    r.beats(1);
    const long off = press + 10 * kBeat;
    for (long f = off + 200; f < off + kBeat; f += 501)
        r.same(f, f);
    assert(! r.looper.state().spec.on());
}

void test_edits()
{
    Rig r;
    r.beats(16);
    r.looper.last(8); // the beat 15 to 16
    r.beats(2);
    assert(r.spec() == beats(15, 1));
    r.same(17 * kBeat + 500, 15 * kBeat + 500);
    r.looper.set({4, 15 * 8});
    r.beats(1);
    r.same(18 * kBeat + 500, 15 * kBeat + 500);
    r.same(18 * kBeat + kBeat / 2 + 500, 15 * kBeat + 500);
    r.looper.set(beats(14, 1));
    r.beats(1);
    r.same(19 * kBeat + 500, 14 * kBeat + 500);
    r.looper.set(beats(4, 3)); // beats 4 to 6: a length of its own, on the master's beats
    r.beats(3);
    for (long k = 0; k < 3; ++k)
        r.same((19 + k) * kBeat + kBeat + 500, (4 + (20 + k - 4) % 3) * kBeat + 500);
    r.looper.set({8, 128}); // no loops there can be
    r.looper.set({4, 15 * 8 + 4});
    assert(r.spec() == beats(4, 3));
    r.looper.set(beats(0, 16)); // all of what played before it
    r.beats(16);
    for (long k = 0; k < 15; ++k)
        r.same((23 + k) * kBeat + kBeat / 2, ((23 + k) % 16) * kBeat + kBeat / 2);
}

// An IN and an OUT: at once when both went by, else as the OUT does, and MAIN until then
void test_places()
{
    Rig r;
    r.beats(22.5);
    r.looper.set(beats(1, 4)); // beats 17 to 20 of MAIN
    r.beats(2);
    assert(! r.looper.state().waits);
    r.same(23 * kBeat + 900, 19 * kBeat + 900);
    r.looper.set({});
    r.beats(1.5); // beat 26, 10 of the round
    r.looper.set(beats(9, 4));
    r.beats(1);
    assert(r.looper.state().waits && r.spec() == beats(9, 4));
    r.same(26 * kBeat + 900, 26 * kBeat + 900);
    r.beats(3);
    r.same(29 * kBeat, 25 * kBeat);
    r.same(29 * kBeat + 900, 25 * kBeat + 900);
    // One from the round before, which the loop's recording holds too
    Rig b;
    b.beats(20.5);
    b.looper.set(beats(1, 2));
    b.beats(1);
    b.looper.set(beats(14, 2));
    b.beats(2);
    assert(! b.looper.state().waits);
    b.same(22 * kBeat + 900, 14 * kBeat + 900);
    // One the held recording has not: MAIN comes back until it has played
    Rig l;
    l.beats(6.5);
    l.looper.set(beats(4, 2));
    l.beats(1);
    l.looper.set(beats(8, 2));
    l.beats(2);
    assert(l.looper.state().waits);
    l.same(8 * kBeat + 900, 8 * kBeat + 900);
    l.beats(2);
    assert(! l.looper.state().waits);
    l.same(10 * kBeat, 8 * kBeat);
    l.same(11 * kBeat + 900, 9 * kBeat + 900);
}

// A round starts on the bar MAIN starts in, and a loop that plays keeps its own
void test_round()
{
    Rig r;
    r.beats(5);
    r.looper.begin();
    assert(std::fabs(r.looper.state().beat - 1) < 0.01f);
    r.beats(3.5);
    r.looper.last(8);
    r.run(kPeriod);
    assert(r.spec() == beats(3, 1));
    r.looper.begin();
    assert(r.spec() == beats(3, 1));
    // The last beats stay in one round: past its end, they are the end of the one before
    Rig l;
    l.beats(17.5);
    l.looper.last(2 * kBar);
    l.beats(1);
    assert(l.spec() == beats(8, 8) && ! l.looper.state().waits);
    l.same(18 * kBeat, 10 * kBeat);
}

// The shortest length holds its time, and the longest is still there long after the recording went past it
void test_ends()
{
    Rig r;
    r.beats(5);
    r.looper.last(1);
    r.beats(3);
    for (int k = 2; k < 24; ++k)
        r.same(5L * kBeat + k * kUnit + 700, 4L * kBeat + 700); // from its beat

    Rig half; // the last half beat that starts on a beat and is over
    half.beats(5);
    half.run(kBeat / 4);
    half.looper.last(4);
    assert((half.spec() == LoopSpec{4, 4 * 8}));
    half.looper.set({});
    half.run(kBeat / 2);
    half.looper.last(4);
    assert((half.spec() == LoopSpec{4, 5 * 8}));

    Rig l;
    l.beats(20);
    l.looper.last(engine::kLoopRoundUnits);
    l.beats(80);
    l.same(99 * kBeat + 900, (99 % 16) * kBeat + 900);
}

// More than was played, or right after a pause: it waits until there is enough
void test_waits()
{
    Rig r;
    r.beats(2);
    r.looper.last(kBar);
    r.run(kPeriod);
    assert(r.looper.state().waits);
    r.beats(1);
    r.same(3 * kBeat, 3 * kBeat);
    r.beats(3);
    assert(! r.looper.state().waits);
    r.same(4 * kBeat, 0); // round on its first frame, as soon as the bar is over
    r.same(5 * kBeat, kBeat);
    r.looper.set({});
    r.on = false;
    r.run(kPeriod * 4);
    r.on = true;
    r.looper.last(8);
    r.run(kPeriod);
    assert(r.looper.state().waits);
    r.beats(3);
    assert(! r.looper.state().waits);
}

// CUE's: the last bar at once, or one that waits until a bar has played since the last change
void test_hold()
{
    Rig r;
    r.beats(10.5);
    r.looper.hold(kBar);
    r.beats(6);
    r.same(10 * kBeat + kBeat / 2 + 900, 6 * kBeat + kBeat / 2 + 900);
    r.same(15 * kBeat, 7 * kBeat);

    Rig c;
    c.beats(10);
    c.looper.changed();
    c.beats(2);
    c.looper.hold(kBar);
    assert(c.looper.state().waits && std::fabs(c.looper.beatsToOut() - 2) < 0.01);
    c.beats(1);
    c.looper.changed(); // changed again while it waits
    c.looper.hold(kBar);
    assert(std::fabs(c.looper.beatsToOut() - 4) < 0.01);
    c.beats(8);
    c.same(17 * kBeat - 900, 17 * kBeat - 900);
    c.same(17 * kBeat + 900, 13 * kBeat + 900);
    c.same(20 * kBeat, 16 * kBeat);
}

// A second looper's round begins where the first one's does
void test_count_as()
{
    Rig a, b;
    a.landing = 4 * kBeat;
    a.beats(4);
    a.landing = INT64_MAX;
    b.beats(4);
    a.looper.land({});
    a.beats(6);
    b.beats(6);
    b.looper.countAs(a.looper);
    a.looper.last(kBar);
    b.looper.last(kBar);
    assert(a.spec().on() && a.spec() == b.spec());
}

// A snapshot's loop: that part of the takes that came with it, once it has played. The takes start whole.
void test_landing()
{
    Rig r;
    r.beats(6);
    r.looper.last(8);
    r.landing = 8 * kBeat;
    r.beats(2);
    r.landing = INT64_MAX;
    r.looper.land({16, 16}); // beats 3 and 4 of the bar from beat 8 on
    assert(r.looper.state().waits && r.looper.state().spec == (LoopSpec{16, 16}));
    r.beats(4);
    r.same(8 * kBeat - 200, 6 * kBeat - 200);
    for (long f = 8 * kBeat - 1; f < 8 * kBeat + 300; ++f) // out by then
        r.same(f, f, f < 8 * kBeat ? 1000 : 1);
    r.same(11 * kBeat + 900, 11 * kBeat + 900);
    r.beats(4);
    r.same(12 * kBeat, 10 * kBeat);
    r.same(12 * kBeat + 900, 10 * kBeat + 900);
    r.same(14 * kBeat + 900, 10 * kBeat + 900);
    r.looper.land({}); // with no time for it: the loop's end fades on top
    r.beats(1);
    assert(r.at(16 * kBeat) >= 16 * kBeat);
    r.same(16 * kBeat + 300, 16 * kBeat + 300);
    assert(! r.looper.state().spec.on());
    r.looper.land({3, 0}); // no loop there can be
    assert(! r.looper.state().spec.on());
}

// Let go on a bar, the takes come whole on it and the round goes on
void test_let_go()
{
    Rig r;
    r.beats(9);
    r.looper.last(8);
    r.landing = 12 * kBeat;
    r.beats(3);
    r.landing = INT64_MAX;
    r.looper.letGo();
    r.beats(1);
    r.same(11 * kBeat + 900, 8 * kBeat + 900);
    for (long f = 12 * kBeat; f < 12 * kBeat + 300; ++f)
        r.same(f, f);
    const auto s = r.looper.state();
    assert(! s.spec.on() && std::fabs(s.beat - 13.0f) < 0.01f);
}

// It follows the master's tempo, and a master that jumps to another beat
void test_tempo()
{
    Rig r;
    r.beats(8);
    r.looper.last(16);
    r.beats(2);
    r.beatFrames = kBeat * 0.9;
    const long from = r.frame;
    r.beats(6);
    for (int k = 0; k < 6; ++k)
        r.same(from + std::lround((k + 0.5) * r.beatFrames), 6 * kBeat + (k % 2) * kBeat + kBeat / 2, 230);
    r.beat += 1;
    const long jump = r.frame;
    r.beats(1);
    r.same(jump + std::lround(0.5 * r.beatFrames), 7 * kBeat + kBeat / 2, 230);
}

// A tempo far from the one it was recorded at: in its place, and at that speed without a jump
void test_far_tempo()
{
    for (const double tempo : {0.2, 0.4, 2.5, 5.0})
    {
        Rig r;
        r.beats(8);
        r.looper.last(16);
        r.beats(2);
        r.beatFrames = kBeat / tempo;
        const long from = r.frame;
        r.beats(6);
        for (int k = 0; k < 6; ++k)
        {
            const long middle = from + std::lround((k + 0.5) * r.beatFrames);
            r.same(middle, 6 * kBeat + (k % 2) * kBeat + kBeat / 2, 230 * tempo + 230);
            for (long f = middle - 1000; k > 0 && f < middle + 1000; ++f)
                assert(std::fabs(r.at(f + 1) - r.at(f) - tempo) < 0.6);
        }
    }
}

// Taken over a change of tempo: each beat is where it was recorded, and goes at the pace of now
void test_tempo_within()
{
    Rig r;
    r.beats(8);
    r.beatFrames = kBeat * 0.9;
    r.beats(1.5);
    r.looper.last(24); // beats 6 and 7 at the first tempo, 8 at the second
    r.run(kPeriod);
    assert(r.spec() == beats(6, 3));
    r.beats(8);
    const auto heardAt = [&](double beat) { return 8 * kBeat + std::lround((beat - 8) * r.beatFrames); };
    for (const double beat : {12.25, 12.75, 13.5, 13.75, 14.5, 15.5})
    {
        const double source = 6 + std::fmod(beat - 6, 3);
        r.same(heardAt(beat), std::lround(source < 8 ? source * kBeat : 8 * kBeat + (source - 8) * r.beatFrames), 230);
    }
}

// It runs on through a pause
void test_pause()
{
    Rig r;
    r.beats(8);
    r.looper.last(8);
    r.beats(1);
    r.on = false;
    r.beats(1);
    r.same(9 * kBeat + 900, 9 * kBeat + 900); // MAIN, which the takes keep silent then
    r.on = true;
    r.beats(1);
    r.same(10 * kBeat + 900, 7 * kBeat + 900);
}

// Nothing jumps: whatever is pressed, whenever, a frame is never far from the one before but through a fade
void test_smooth()
{
    Rig r;
    r.beats(20);
    unsigned seed = 7;
    const auto next = [&] { return seed = seed * 1103515245u + 12345u, (seed >> 16) & 0x7fffu; };
    for (int k = 0; k < 400; ++k)
    {
        const LoopSpec to{1 << (next() % 8), static_cast<int>(next() % 16) * 8};
        if (const unsigned what = next() % 8; what == 0)
            r.looper.set({});
        else if (what == 1)
            r.looper.last(to.length);
        else if (what == 2)
            r.looper.begin();
        else
            r.looper.set(to);
        r.run(static_cast<long>(next() % 3000) + 1);
        const auto s = r.looper.state();
        assert(s.spec.valid() && s.progress >= 0 && s.progress <= 1 && s.beat >= 0 && s.beat <= 16);
    }
    const double most = 32.0 * kBeat / engine::Looper::kFade + 100; // the widest jump there is, over a fade
    for (std::size_t f = 1; f < r.heard.size(); ++f)
        assert(std::fabs(static_cast<double>(r.heard[f] - r.heard[f - 1])) < most);
}
} // namespace

int main()
{
    test_bar();
    test_edits();
    test_places();
    test_round();
    test_ends();
    test_waits();
    test_hold();
    test_count_as();
    test_landing();
    test_let_go();
    test_tempo();
    test_far_tempo();
    test_tempo_within();
    test_pause();
    test_smooth();
    std::puts("looper_test ok");
}
