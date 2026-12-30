// MAIN's loop (engine/Looper.h). MAIN is a ramp here, so every frame heard says which frame of MAIN it is.
#include "engine/Looper.h"

#include <algorithm>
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
    // Loops the last `length` that are over in this round, on the grid of their length
    void last(int length)
    {
        const int grid = length % engine::kLoopBarUnits == 0
                             ? engine::kLoopBarUnits
                             : std::max((length & (length - 1)) == 0 ? length : 0, engine::kLoopUnitsPerBeat);
        const int here = static_cast<int>(looper.state().beat * engine::kLoopUnitsPerBeat + 0.01f);
        looper.set({length, std::clamp((here - length) / grid * grid, 0, engine::kLoopRoundUnits - length)});
    }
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
    r.last(kBar);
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
    r.beats(15.5);
    r.looper.set(beats(15, 1));
    r.beats(2.5);
    assert(r.spec() == beats(15, 1));
    r.same(17 * kBeat + 500, 15 * kBeat + 500);
    r.looper.set({4, 15 * 8});
    r.beats(1);
    r.same(18 * kBeat + 500, 15 * kBeat + 500);
    r.same(18 * kBeat + kBeat / 2 + 500, 15 * kBeat + 500);
    r.looper.set(beats(14, 1));
    r.beats(1);
    r.same(19 * kBeat + 500, 14 * kBeat + 500);
    r.looper.set(beats(4, 3)); // beats 4 to 6, none of them the one heard: as far in as that is from their start
    r.beats(3);
    for (long k = 0; k < 3; ++k)
        r.same((19 + k) * kBeat + kBeat + 500, (4 + (k + 1) % 3) * kBeat + 500);
    r.looper.set({8, 128}); // no loops there can be
    r.looper.set({4, 15 * 8 + 4});
    assert(r.spec() == beats(4, 3));
    r.looper.set(beats(0, 16)); // all of what played before it, on from the beat heard
    r.beats(16);
    for (long k = 0; k < 15; ++k)
        r.same((23 + k) * kBeat + kBeat / 2, ((5 + k) % 16) * kBeat + kBeat / 2);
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
}

// A loop made one that starts ahead goes on until that has played, on the beat and with MAIN never heard
void test_resize()
{
    const auto loops = [](const Rig& r, double from, double to, int start, int length, int turn = 0) // turn: beats late
    {
        for (long f = std::lround(from * kBeat) + 200; f < std::lround(to * kBeat); f += 499)
            if (const long into = (f - static_cast<long>(start + turn) * kBeat) % (static_cast<long>(length) * kBeat);
                into < static_cast<long>(length) * kBeat - 200)
                r.same(f, static_cast<long>(start) * kBeat + into);
    };
    Rig r;
    r.beats(6.5);
    r.looper.set(beats(4, 2));
    r.beats(1);
    r.looper.set(beats(8, 8));
    r.beats(1);
    const auto s = r.looper.state();
    assert(! s.waits && s.spec == beats(4, 2) && s.next == beats(8, 8) && s.asked() == beats(8, 8));
    r.looper.set(beats(8, 2)); // another meanwhile
    r.beats(2);
    assert(r.spec() == beats(8, 2) && ! r.looper.state().next.on());
    r.looper.set(beats(4, 8));
    r.looper.set(beats(8, 2)); // back to the one that plays
    r.beats(3);
    assert(r.spec() == beats(8, 2) && ! r.looper.state().next.on());
    loops(r, 6.5, 10 - 0.02, 4, 2);
    loops(r, 10, 13, 8, 2);
    // A beat went by under it, so it is there at once
    r.looper.set(beats(11, 2));
    r.beats(1.5);
    loops(r, 13.5, 15, 11, 2);
    // The round is still there long after, whatever of it is asked for
    r.beats(80);
    const double now = static_cast<double>(r.frame) / kBeat;
    r.looper.set(beats(0, 16));
    r.beats(16);
    loops(r, now, now + 16, 0, 16, 84); // it was on beat 11 at 95

    // A pause cut the held recording short: the one after it is taken
    Rig p;
    p.beats(6.5);
    p.looper.set(beats(4, 2));
    p.beats(1);
    p.on = false;
    p.beats(1);
    p.on = true;
    p.beats(0.5);
    p.looper.set(beats(12, 2));
    p.beats(8);
    assert(p.spec() == beats(12, 2) && ! p.looper.state().next.on());
    loops(p, 9, 14 - 0.02, 4, 2);
    loops(p, 14, 17, 12, 2);
}

// The beats heard go on one after the other however the loop is resized, into ones played since it was taken
void test_runs_on()
{
    const auto plays = [](Rig& r, std::initializer_list<int> beatsHeard) // from the next beat on
    {
        const long from = std::lround(static_cast<double>(r.frame) / kBeat + 0.5);
        r.beats(static_cast<double>(beatsHeard.size()));
        for (long k = 0; const int beat : beatsHeard)
        {
            if (from + k < r.frame / kBeat)
                for (const int f : {0, 1, 900, kBeat / 2, kBeat - 200})
                    r.same((from + k) * kBeat + f, static_cast<long>(beat) * kBeat + f);
            ++k;
        }
    };
    Rig r;
    r.beats(5.5);
    r.looper.set(beats(4, 1));
    r.beats(1);
    r.looper.set(beats(4, 8));                                       // most of it still to come
    assert(r.spec() == beats(4, 8) && ! r.looper.state().next.on()); // at once
    plays(r, {5, 6, 7, 8, 9, 10, 11, 4, 5, 6});
    assert(r.spec() == beats(4, 8));
    r.looper.set(beats(5, 4)); // the IN moves under the beat heard
    plays(r, {7, 8, 5, 6, 7, 8, 5});
    r.looper.set(beats(2, 7)); // and back to before it
    plays(r, {6, 7, 8, 2, 3, 4});

    Rig eighth;
    eighth.beats(5.5);
    eighth.looper.set({1, 4 * 8});
    eighth.beats(6);
    eighth.looper.set(beats(4, 4));
    plays(eighth, {5, 6, 7, 4, 5, 6});
    for (const int length : {8, 4, 2, 1, 2, 4, 8}) // halved and doubled off the beat, whole beats are on it again
    {
        eighth.looper.set({length, 4 * 8});
        eighth.run(kBeat * 3 / 8 + 77);
    }
    eighth.run((kBeat - eighth.frame % kBeat) + kBeat / 3);
    eighth.looper.set(beats(4, 2));
    plays(eighth, {5, 4, 5, 4});

    Rig three; // one that waited for the next round keeps its place
    three.on = false;
    three.beats(3);
    three.on = true;
    three.beats(3);
    three.looper.set(beats(1, 3));
    three.beats(15);
    three.same(20 * kBeat + 900, 17 * kBeat + 900);

    Rig cut; // a pause before the new beats have played: the loop before it, until they have
    cut.beats(5.5);
    cut.looper.set(beats(4, 1));
    cut.beats(1);
    cut.looper.set(beats(4, 8));
    cut.beats(1);
    cut.on = false;
    cut.beats(1);
    cut.on = true;
    cut.beats(2);
    assert(cut.looper.state().asked() == beats(4, 8) && cut.spec() == beats(4, 1));
    cut.same(10 * kBeat + 900, 4 * kBeat + 900);
    cut.beats(30);
    assert(cut.spec() == beats(4, 8) && ! cut.looper.state().next.on());
}

// A round starts on the bar MAIN starts in, and a loop that plays keeps its own
void test_round()
{
    Rig r;
    r.beats(5);
    r.looper.begin();
    assert(std::fabs(r.looper.state().beat - 1) < 0.01f);
    r.beats(3.5);
    r.last(8);
    r.run(kPeriod);
    assert(r.spec() == beats(3, 1));
    r.looper.begin();
    assert(r.spec() == beats(3, 1));
}

// The shortest length holds its time, and the longest is still there long after the recording went past it
void test_ends()
{
    Rig r;
    r.beats(5);
    r.last(1);
    r.beats(3);
    for (int k = 2; k < 24; ++k)
        r.same(5L * kBeat + k * kUnit + 700, 4L * kBeat + 700); // from its beat

    Rig half; // the last half beat that starts on a beat and is over
    half.beats(5);
    half.run(kBeat / 4);
    half.last(4);
    assert((half.spec() == LoopSpec{4, 4 * 8}));
    half.looper.set({});
    half.run(kBeat / 2);
    half.last(4);
    assert((half.spec() == LoopSpec{4, 5 * 8}));

    Rig l;
    l.beats(20);
    l.last(engine::kLoopRoundUnits);
    l.beats(80);
    l.same(99 * kBeat + 900, (16 + 99 % 16) * kBeat + 900);
}

// More than was played, or right after a pause: it waits until there is enough
void test_waits()
{
    Rig r;
    r.beats(2);
    r.last(kBar);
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
    r.looper.set(beats(7, 1));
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
    a.last(kBar);
    b.last(kBar);
    assert(a.spec().on() && a.spec() == b.spec());
}

// A snapshot's loop: that part of the takes that came with it, once it has played. The takes start whole.
void test_landing()
{
    Rig r;
    r.beats(6);
    r.last(8);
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
    r.last(8);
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
    r.last(16);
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
        r.last(16);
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
    r.last(24); // beats 6 and 7 at the first tempo, 8 at the second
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
    r.last(8);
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
            r.last(to.length);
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
    test_resize();
    test_runs_on();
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
