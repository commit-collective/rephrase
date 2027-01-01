// Host tests of the takes (scripts/host-tests.sh): the capture ring, the boundary maths, a take's length, arming,
// cancelling, the loop and its realignment, all on a click track made here.
#include "app/AudioPool.h"
#include "engine/BeatGrid.h"
#include "engine/CaptureRing.h"
#include "engine/Takes.h"
#include "engine/TakesSnapshot.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <tuple>
#include <utility>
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

bool near(double a, double b, double within = 1e-6)
{
    return std::fabs(a - b) <= within;
}

void ring()
{
    std::vector<float> storage(2 * 100);
    engine::CaptureRing r;
    r.attach(storage.data(), 100);
    std::vector<float> l(70), rr(70);
    for (int pass = 0; pass < 3; ++pass) // 210 frames: the first 110 are gone
    {
        for (int i = 0; i < 70; ++i)
        {
            l[static_cast<std::size_t>(i)] = static_cast<float>(pass * 70 + i);
            rr[static_cast<std::size_t>(i)] = -static_cast<float>(pass * 70 + i);
        }
        r.write(l.data(), rr.data(), 70);
    }
    CHECK(r.written() == 210);
    CHECK(r.oldest() == 110);
    CHECK(! r.holds(109, 120));
    CHECK(r.holds(110, 210));
    CHECK(! r.holds(200, 211));
    // A retro take: the last 50 frames, across the ring's end.
    std::vector<float> out(2 * 50);
    r.read(160, 50, out.data());
    bool same = true;
    for (int i = 0; i < 50; ++i)
        same = same && out[2 * static_cast<std::size_t>(i)] == static_cast<float>(160 + i) &&
               out[2 * static_cast<std::size_t>(i) + 1] == -static_cast<float>(160 + i);
    CHECK(same);
    r.write(nullptr, nullptr, 5); // no input: silence
    r.read(210, 5, out.data());
    CHECK(out[0] == 0.0f && out[9] == 0.0f);
    r.forget(); // another source from here: nothing before it is held
    CHECK(r.oldest() == 215 && ! r.holds(214, 215));
    r.write(nullptr, nullptr, 5);
    CHECK(r.holds(215, 220));
}

void grid()
{
    CHECK(near(engine::framesPerBeat(120, 44100), 22050));
    CHECK(engine::framesPerBeat(0, 44100) == 0);

    engine::Grid g;
    g.valid = true;
    g.framesPerBeat = 1000;
    g.anchor = {5000, 3, 35}; // beat 3 of bar 9 (beats 33 to 36)
    const auto b = g.beatAt(2);
    CHECK(near(b.frame, 7000) && b.barBeat == 1 && b.trackBeat == 37);
    CHECK(g.beatAt(-3).barBeat == 4 && g.beatAt(-3).trackBeat == 32);

    // The bar: the next downbeat, beat 37.
    auto s = engine::nextStart(g, 5001, 4);
    CHECK(s && near(s->frame, 7000) && s->trackBeat == 37);
    // A boundary exactly on the frame is taken.
    s = engine::nextStart(g, 7000, 4);
    CHECK(s && near(s->frame, 7000));
    // Every beat, every two beats.
    s = engine::nextStart(g, 5001, 1);
    CHECK(s && near(s->frame, 6000) && s->barBeat == 4);
    s = engine::nextStart(g, 5001, 2);
    CHECK(s && near(s->frame, 7000));
    // Two bars: bars 0, 2, 4 of the track, so beat 41 (bar 10 is odd: skipped).
    s = engine::nextStart(g, 5001, 8);
    CHECK(s && s->trackBeat == 41 && near(s->frame, 11000));
    s = engine::nextStart(g, 5001, 16);
    CHECK(s && s->trackBeat == 49);
    // A retro take ends on the last boundary at or before a frame.
    s = engine::lastStart(g, 6999, 4);
    CHECK(s && near(s->frame, 3000) && s->trackBeat == 33);
    s = engine::lastStart(g, 7000, 4);
    CHECK(s && near(s->frame, 7000));
    s = engine::lastStart(g, 6999, 1);
    CHECK(s && near(s->frame, 6000));
    // Without the track's beat, every bar.
    g.anchor.trackBeat = 0;
    s = engine::nextStart(g, 5001, 16);
    CHECK(s && near(s->frame, 7000));

    // In a loop of 8 beats from 33, the loop's first beat, wrapping in the track.
    g.anchor = {5000, 3, 35};
    g.loopBeats = 8;
    g.loopFirst = 33;
    CHECK(g.beatAt(6).trackBeat == 33);
    s = engine::nextStart(g, 5001, 4);
    CHECK(s && s->trackBeat == 33 && near(s->frame, 11000));

    // MAIN's own loop of 2 beats: from its first beat, whatever the bar, and the deck's beats run on
    engine::Grid own;
    own.valid = true;
    own.anchor = {5000, 3, 35};
    own.framesPerBeat = 1000;
    own.loopBeats = 2;
    own.loopAt = 2010;
    s = engine::nextStart(own, 5001, 4);
    CHECK(s && near(s->frame, 6000) && s->barBeat == 4 && s->trackBeat == 36);
    s = engine::lastStart(own, 5001, 4);
    CHECK(s && near(s->frame, 4000));
    own.loopAt = 9010; // it waits: not a whole number of loops before its start
    own.loopWaits = true;
    s = engine::nextStart(own, 5001, 4);
    CHECK(s && near(s->frame, 9000));
    CHECK(! engine::lastStart(own, 8001, 4));
    own.loopWaits = false;
    own.loopBeats = 0; // not whole beats: on the grid
    s = engine::nextStart(own, 5001, 4);
    CHECK(s && near(s->frame, 7000));

    g.valid = false;
    CHECK(! engine::nextStart(g, 0, 4));

    // A take's length from the loop.
    CHECK(engine::takeBeats(8, 4) == 8);
    CHECK(engine::takeBeats(32, 4) == 32);
    CHECK(engine::takeBeats(3, 4) == 4);
    CHECK(engine::takeBeats(64, 16) == 16);
    CHECK(engine::takeBeats(0, 2) == 2);

    // Which beat of a take a beat of the deck is.
    const engine::Beat start{0, 1, 33};
    CHECK(engine::takeBeatOf({0, 1, 41}, start, 8, 0) == 0);
    CHECK(engine::takeBeatOf({0, 1, 37}, start, 8, 0) == 4);
    CHECK(engine::takeBeatOf({0, 1, 0}, start, 8, 3.6) == 4); // by the bar, the nearest
    CHECK(engine::takeBeatOf({0, 1, 0}, start, 8, 7.4) == 0); // round the end
    CHECK(engine::takeBeatOf({0, 1, 0}, {0, 3, 0}, 8, 1.8) == 2);
}

// A deck at 120 BPM (22050 frames a beat): a click of 1 on each downbeat, 0.5 on the other beats, the packets on the
// beats. Periods of 256 frames unless a test picks others.
struct Bench
{
    static constexpr double kFpb = 22050;
    int periodFrames = 256;
    std::vector<float> storage = std::vector<float>(2 * 44100 * 40);
    engine::CaptureRing ring;
    engine::TakeBank bank;
    std::vector<float> take = std::vector<float>(2 * 44100 * 20);
    std::uint64_t at = 0;
    double deckZero = 10000; // the frame of beat 1 (barBeat 1) of the track
    double fpb = kFpb;       // the deck's tempo
    bool playing = true;
    bool resend = false; // each downbeat's packet comes twice, the second with its frame estimated 0.4 beat later
    std::vector<float> mainL;
    int tap = 0;                // the take INPUT listens to, on MAIN or not. -1 none
    std::vector<float> tappedL; // what it hears of it
    // The deck is the input and the master. With masterShift, the master is another deck in sync, its bars that many
    // beats later.
    int masterShift = 0;
    // With masterFpb, the master is another deck at its own tempo, its beat 0 on deckZero.
    double masterFpb = 0;
    double masterBeat = 0;   // with masterFpb: where its beats really fall apart, when not what it announces
    bool masterGone = false; // with masterFpb: the master's beats stop
    long jitterBeat = -1;    // with masterFpb: the packet of this beat of the master's comes jitterFrames late
    double jitterFrames = 0;
    int deck = 1;            // the input deck
    std::uint64_t track = 1; // the track it plays, 0 when not known
    void send(engine::Grid g)
    {
        g.deck = deck;
        bank.setGrid(g);
        auto m = g;
        m.anchor.barBeat = (g.anchor.barBeat - 1 + 4 - masterShift) % 4 + 1;
        bank.setMasterGrid(m);
    }
    engine::Grid resent(const engine::Grid& g)
    {
        send(g);
        auto again = g;
        again.anchor.frame += 0.4 * kFpb;
        again.packetNs += 5000000; // in a later receive: a later time
        return again;
    }

    Bench()
    {
        ring.attach(storage.data(), 44100 * 40);
        engine::TakeSettings s;
        bank.setSettings(s);
        events();
    }
    float click(std::uint64_t f) const
    {
        const double k = (static_cast<double>(f) - deckZero) / fpb;
        if (k < 0 || std::fabs(k - std::round(k)) * fpb > 0.5)
            return 0.0f;
        return static_cast<long>(std::llround(k)) % 4 == 0 ? 1.0f : 0.5f;
    }
    void period()
    {
        const auto n = static_cast<std::size_t>(periodFrames);
        std::vector<float> l(n), r(n), ml(n), mr(n), tl(n), tr(n);
        for (std::size_t i = 0; i < n; ++i)
            l[i] = r[i] = click(at + i);
        ring.write(l.data(), r.data(), n);
        // The packet of each beat that began by the end of this period.
        const double beat = std::floor((static_cast<double>(at + n) - deckZero) / fpb);
        engine::Grid g;
        g.valid = playing && beat >= 0;
        g.framesPerBeat = fpb;
        g.anchor.frame = deckZero + beat * fpb;
        g.anchor.barBeat = static_cast<int>(static_cast<long>(beat) % 4) + 1;
        g.anchor.trackBeat = static_cast<std::uint32_t>(beat) + 1;
        g.packetNs = static_cast<std::int64_t>(g.anchor.frame * 1e9 / 44100.0) + 1;
        g.track = g.valid ? track : 0; // as Home sends it: named only while it beats
        if (masterFpb > 0)
        {
            g.deck = deck;
            bank.setGrid(g);
            const double every = masterBeat > 0 ? masterBeat : masterFpb;
            const double mbeat = std::floor((static_cast<double>(at + n) - deckZero) / every);
            engine::Grid m;
            m.valid = mbeat >= 0 && ! masterGone;
            m.framesPerBeat = masterFpb;
            m.anchor.frame = deckZero + mbeat * every + (static_cast<long>(mbeat) == jitterBeat ? jitterFrames : 0);
            m.anchor.barBeat = static_cast<int>(static_cast<long>(mbeat) % 4) + 1;
            m.anchor.trackBeat = static_cast<std::uint32_t>(mbeat) + 1;
            m.packetNs = static_cast<std::int64_t>(m.anchor.frame * 1e9 / 44100.0) + 1;
            m.deck = 2;
            bank.setMasterGrid(m);
        }
        else
            send(resend && g.anchor.barBeat == 1 ? resent(g) : g);
        bank.startPeriod();
        bank.process(ring, at, periodFrames, ml.data(), mr.data(), tap, tl.data(), tr.data());
        tappedL.insert(tappedL.end(), tl.begin(), tl.end());
        mainL.insert(mainL.end(), ml.begin(), ml.end());
        at += n;
    }
    void runUntil(std::uint64_t frame)
    {
        while (at < frame)
            period();
    }
    std::vector<engine::TakeEvent> events()
    {
        std::vector<engine::TakeEvent> out;
        for (engine::TakeEvent e; bank.popEvent(e);)
            if (e.kind != engine::TakeEvent::Kind::Bar) // the drift trace, read by the tests that ask for it
                out.push_back(e);
        return out;
    }
};

void armAndLoop()
{
    Bench b;
    b.runUntil(10000 + 5 * 22050 + 300); // in beat 2 of bar 2
    CHECK(b.bank.arm(0, b.take.data(), 44100 * 20, b.at));
    CHECK(! b.bank.arm(0, b.take.data(), 44100 * 20, b.at)); // armed already
    CHECK(b.bank.info(0).state == engine::TakeState::Armed);
    CHECK(near(b.bank.info(0).waitBeats, 3, 0.1));
    b.runUntil(10000 + 8 * 22050 + 512);
    CHECK(b.bank.info(0).state == engine::TakeState::Recording);
    auto ev = b.events();
    CHECK(ev.size() == 1 && ev[0].kind == engine::TakeEvent::Kind::Started && ev[0].value == 1);
    b.runUntil(10000 + 12 * 22050 + 1024); // 4 beats and the seam
    CHECK(b.bank.info(0).state == engine::TakeState::Playing);
    CHECK(b.bank.info(0).beats == 4);
    CHECK(b.bank.length(0) == 4 * 22050);
    ev = b.events();
    CHECK(ev.size() == 1 && ev[0].kind == engine::TakeEvent::Kind::Finished);
    // It starts on the downbeat, the other beats where they were, and the seam brings the next downbeat in.
    const float* t = b.bank.frames(0);
    CHECK(near(t[0], 1.0f) && near(t[2 * 22050], 0.5f) && near(t[2 * 44100], 0.5f));
    CHECK(t[2 * 1] == 0.0f && t[2 * 22049] == 0.0f);
    // It plays on from its end at once, heard by INPUT alone, in time with the deck.
    CHECK(b.bank.info(0).launchBeats < 0);
    b.runUntil(10000 + 20 * 22050 + 2000);
    const auto downbeat = static_cast<std::size_t>(10000 + 16 * 22050);
    CHECK(near(b.tappedL[downbeat], 1.0f, 1e-3) && near(b.tappedL[downbeat + 22050], 0.5f, 1e-3));
    CHECK(near(b.tappedL[downbeat - 3 * 22050], 0.5f, 1e-3)); // beat 13: the first beat after its end
    CHECK(b.tappedL[downbeat + 1] == 0.0f);
    CHECK(b.mainL[downbeat] == 0.0f);
    CHECK(b.events().empty()); // in line: no move
}

// Performing mode's knobs on a playing take: LENGTH shortens its round, START moves where it reads, LEVEL scales it,
// all in the take's phase on the bars.
void knobs()
{
    Bench b;
    b.runUntil(10000 + 5 * 22050 + 300);
    CHECK(b.bank.arm(0, b.take.data(), 44100 * 20, b.at));
    b.runUntil(10000 + 20 * 22050 + 2000); // cut from beat 8, playing off MAIN
    engine::TakeControls k;
    k.lengthQuarters = 4; // one beat: the downbeat over and over
    b.bank.setControls(0, k);
    b.runUntil(10000 + 26 * 22050);
    const auto at = [&](int beat) { return b.tappedL[static_cast<std::size_t>(10000 + beat * 22050)]; };
    CHECK(near(at(24), 1.0f, 1e-3) && near(at(25), 1.0f, 1e-3));
    k.start16 = 16; // from its second beat
    b.bank.setControls(0, k);
    b.runUntil(10000 + 30 * 22050);
    CHECK(near(at(28), 0.5f, 1e-3) && near(at(29), 0.5f, 1e-3));
    k = {};
    k.level10 = -60;
    b.bank.setControls(0, k);
    b.runUntil(10000 + 34 * 22050);
    CHECK(near(at(32), engine::levelGain(-60), 1e-3) && near(at(33), 0.5f * engine::levelGain(-60), 1e-3));
    // Past its bounds: kept to the take, all four beats from its last sixteenth, so its top comes 1/16 beat later
    k.lengthQuarters = 64;
    k.start16 = 500;
    b.bank.setControls(0, k);
    b.runUntil(10000 + 38 * 22050);
    const auto top = static_cast<std::size_t>(10000 + 36 * 22050 + 4 * 22050 - std::llround(63 * 22050 / 16.0));
    CHECK(near(b.tappedL[top], engine::levelGain(-60), 1e-3));
}

// Its downbeat, a click, on each of the master's bars from `from` to `to`, within a frame
int clicksOnBars(const Bench& b, int from, int to, bool main = false)
{
    const auto& heard = main ? b.mainL : b.tappedL;
    int onBar = 0;
    for (int bar = from; bar < to; ++bar)
    {
        const double at = b.deckZero + bar * 4 * b.masterFpb;
        float best = 0;
        for (int d = -1; d <= 1; ++d)
            best = std::max(best, std::fabs(heard[static_cast<std::size_t>(std::llround(at) + d)]));
        onBar += best > 0.45f; // a click between two frames is read half on each
    }
    return onBar;
}

int realigned(Bench& b)
{
    int moved = 0;
    for (const auto& e : b.events())
        moved += e.kind == engine::TakeEvent::Kind::Realigned;
    return moved;
}

// Tempo follow: a take cut at 126 plays on a master at 128, at the master's tempo, its top on the master's bars round
// after round, with no move back in line once it settled. The master then moves to 132 at once: the take follows it
// and stays on its bars, eased back without a jump.
void followsTheTempo()
{
    Bench b;
    b.runUntil(10000 + 5 * 22050 + 300);
    CHECK(b.bank.arm(0, b.take.data(), 44100 * 20, b.at));
    b.runUntil(10000 + 13 * 22050);            // cut, playing off MAIN
    b.masterFpb = Bench::kFpb * 126.0 / 128.0; // the master at 128 for a take at 126: 1.6 % faster
    b.deckZero = 10000 + 16 * 22050;           // its beat 0 on the next bar of the old tempo
    b.runUntil(static_cast<std::uint64_t>(b.deckZero + 8 * b.masterFpb));
    (void)b.events();
    b.runUntil(static_cast<std::uint64_t>(b.deckZero + 400 * b.masterFpb)); // 100 bars, 100 rounds
    CHECK(realigned(b) == 0);
    CHECK(clicksOnBars(b, 90, 100) == 10);
    b.deckZero += 400 * b.masterFpb; // a bar
    b.masterFpb = Bench::kFpb * 126.0 / 132.0;
    b.runUntil(static_cast<std::uint64_t>(b.deckZero + 400 * b.masterFpb));
    CHECK(realigned(b) == 0);
    CHECK(clicksOnBars(b, 10, 100) == 90);
}

// A master far from the tempo a take was cut at, as the own clock's widest RANGE goes: the take still keeps its bars
void followsFarTempos()
{
    for (const double tempo : {0.2, 0.45, 2.5, 5.0})
    {
        Bench b;
        b.runUntil(10000 + 5 * 22050 + 300);
        CHECK(b.bank.arm(0, b.take.data(), 44100 * 20, b.at));
        b.runUntil(10000 + 13 * 22050);
        b.masterFpb = Bench::kFpb / tempo;
        b.deckZero = 10000 + 16 * 22050;
        b.runUntil(static_cast<std::uint64_t>(b.deckZero + 24 * b.masterFpb));
        while (! b.events().empty())
        {
        }
        b.runUntil(static_cast<std::uint64_t>(b.deckZero + 80 * b.masterFpb));
        int bars = 0;
        for (engine::TakeEvent e; b.bank.popEvent(e);)
            if (e.kind == engine::TakeEvent::Kind::Bar) // how far it is off the master's bar
            {
                ++bars;
                CHECK(std::fabs(e.value) < 50);
            }
        CHECK(bars > 0);
    }
}

// A take cut on SLICE under a slower master: its top and its beats on the master's, round after round, its clicks as
// they were recorded, and moved to REPITCH and back while it plays. The settings only start the takes to come.
void slicesFollowTheTempo()
{
    Bench b;
    engine::TakeSettings s;
    s.warp = {engine::Warp::Slice, 4, engine::SliceGap::Silence};
    b.bank.setSettings(s);
    b.runUntil(10000 + 5 * 22050 + 300);
    CHECK(b.bank.arm(0, b.take.data(), 44100 * 20, b.at));
    b.runUntil(10000 + 13 * 22050);
    CHECK(b.bank.info(0).warp == s.warp);
    b.bank.setSettings({});
    b.masterFpb = Bench::kFpb * 120.0 / 100.0;
    b.deckZero = 10000 + 16 * 22050;
    b.runUntil(static_cast<std::uint64_t>(b.deckZero + 8 * b.masterFpb));
    (void)b.events();
    b.runUntil(static_cast<std::uint64_t>(b.deckZero + 200 * b.masterFpb));
    CHECK(b.bank.info(0).warp == s.warp && realigned(b) == 0);
    CHECK(clicksOnBars(b, 10, 50) == 40);
    engine::TakeControls k;
    for (const auto mode : {engine::Warp::Repitch, engine::Warp::Slice})
    {
        k.warp.mode = mode;
        CHECK(b.bank.setControls(0, k));
        const int bar = static_cast<int>((static_cast<double>(b.at) - b.deckZero) / (4 * b.masterFpb)) + 2;
        b.runUntil(static_cast<std::uint64_t>(b.deckZero + (bar + 10) * 4 * b.masterFpb));
        CHECK(b.bank.info(0).warp.mode == mode && clicksOnBars(b, bar, bar + 9) == 9);
    }
}

// A groove on and off a playing take, on REPITCH and on SLICE: its top stays on the master's bars, as the first slice
// always plays, and with it off the take plays as before
void groovesKeepTheBars()
{
    for (const auto mode : {engine::Warp::Repitch, engine::Warp::Slice})
    {
        Bench b;
        b.runUntil(10000 + 5 * 22050 + 300);
        CHECK(b.bank.arm(0, b.take.data(), 44100 * 20, b.at));
        b.runUntil(10000 + 13 * 22050);
        b.masterFpb = Bench::kFpb * 120.0 / 100.0;
        b.deckZero = 10000 + 16 * 22050;
        b.runUntil(static_cast<std::uint64_t>(b.deckZero + 8 * b.masterFpb));
        (void)b.events();
        engine::TakeControls k;
        k.warp.mode = mode;
        for (const int pick : {1, 4, 0})
        {
            k.groove.pick.fill(static_cast<std::uint8_t>(pick));
            CHECK(b.bank.setControls(0, k));
            const int bar = static_cast<int>((static_cast<double>(b.at) - b.deckZero) / (4 * b.masterFpb)) + 2;
            b.runUntil(static_cast<std::uint64_t>(b.deckZero + (bar + 10) * 4 * b.masterFpb));
            CHECK(clicksOnBars(b, bar, bar + 9) == 9 && realigned(b) == 0);
        }
    }
}

// VARY: every 8 bars from its launch the take goes to a gentle variation, back, and to another one, on the bar and in
// phase. A change by the player counts again, and a launch starts from the groove itself.
void varies()
{
    for (const auto mode : {engine::Warp::Repitch, engine::Warp::Slice})
    {
        Bench b;
        b.runUntil(10000 + 5 * 22050 + 300);
        CHECK(b.bank.arm(0, b.take.data(), 44100 * 20, b.at));
        b.runUntil(10000 + 13 * 22050);
        b.masterFpb = Bench::kFpb * 120.0 / 100.0;
        b.deckZero = 10000 + 16 * 22050;
        engine::TakeControls k;
        k.warp.mode = mode;
        k.groove.varyBars = 8;
        CHECK(b.bank.setControls(0, k));
        const auto heard = [&] { return b.bank.info(0).groove; };
        const auto barNow = [&] { return (static_cast<double>(b.at) - b.deckZero) / (4 * b.masterFpb); };
        // The bar the groove heard changes at, and it is on the line, a few periods early at most
        const auto next = [&]
        {
            const auto was = heard();
            const double until = barNow() + 20;
            while (heard() == was && barNow() < until)
                b.period();
            const double bar = std::round(barNow());
            CHECK(std::fabs(barNow() - bar) * 4 * b.masterFpb < 4 * b.periodFrames);
            return static_cast<int>(bar);
        };
        const auto launch = [&](int bar) // off MAIN when it is there, and on it from its top on the bar
        {
            b.runUntil(static_cast<std::uint64_t>(b.deckZero + (bar - 2) * 4 * b.masterFpb + 5000));
            if (b.bank.info(0).onMain)
                b.bank.toggleMain(0);
            b.runUntil(static_cast<std::uint64_t>(b.deckZero + (bar - 1) * 4 * b.masterFpb + 5000));
            CHECK(! b.bank.info(0).onMain);
            b.bank.toggleMain(0);
        };
        launch(6);
        b.runUntil(static_cast<std::uint64_t>(b.deckZero + 6 * 4 * b.masterFpb + 5000));
        CHECK(b.bank.info(0).onMain && heard() == k.groove);
        (void)b.events();
        const int first = next();
        CHECK(first == 14);
        const auto one = heard();
        CHECK(one.on() && one != k.groove && one.varyBars == 8);
        CHECK(next() == first + 8 && heard() == k.groove);
        CHECK(next() == first + 16 && heard().on() && heard() != one);
        CHECK(clicksOnBars(b, first, first + 15, true) == 15 && realigned(b) == 0);

        // The player puts one on halfway: 8 bars from there. What it moves to keeps it, or is one more of its row
        b.runUntil(static_cast<std::uint64_t>(b.deckZero + (first + 20) * 4 * b.masterFpb + 5000));
        k.groove.pick[0] = 1;
        CHECK(b.bank.setControls(0, k));
        b.period();
        CHECK(heard() == k.groove);
        CHECK(next() == first + 28 && heard() != k.groove && heard().on());
        // A knob of something else does not
        k.level10 = -30;
        CHECK(b.bank.setControls(0, k));
        CHECK(next() == first + 36 && heard() == k.groove);
        // Launched again in the middle of a variation: its own at once, and 8 bars from there
        CHECK(next() == first + 44);
        launch(first + 48);
        b.runUntil(static_cast<std::uint64_t>(b.deckZero + (first + 48) * 4 * b.masterFpb + 5000));
        CHECK(heard() == k.groove);
        // Off in the middle of a variation: its own groove at once, for good
        CHECK(next() == first + 56);
        k.groove.varyBars = 0;
        CHECK(b.bank.setControls(0, k));
        b.period();
        CHECK(heard() == k.groove);
        b.runUntil(b.at + static_cast<std::uint64_t>(20 * 4 * b.masterFpb));
        CHECK(heard() == k.groove);
        k.groove.varyBars = 7; // not one of them
        CHECK(b.bank.setControls(0, k));
        b.period();
        CHECK(heard().varyBars == 0);
    }
}

// A session loaded again gives its takes other ids: a pad varies the same way all the same, and two pads do not
void variesAsItsPad()
{
    const auto first = [](int slot, std::uint32_t id)
    {
        Bench b;
        b.runUntil(10000 + 5 * 22050 + 300);
        engine::TakeBank::Restored r;
        r.id = id;
        r.buffer = b.take.data();
        r.length = 16 * 22050;
        r.cutBeats = 16;
        r.cutFramesPerBeat = 22050;
        r.controls.groove.varyBars = 8;
        CHECK(b.bank.restore(slot, r));
        const auto end = b.at + static_cast<std::uint64_t>(12 * 4 * Bench::kFpb);
        while (b.bank.info(slot).groove == r.controls.groove && b.at < end)
            b.period();
        CHECK(b.bank.info(slot).groove.on());
        return b.bank.info(slot).groove;
    };
    CHECK(first(0, 3) == first(0, 8) && first(0, 3) != first(1, 3));
}

// LENGTH at a quarter beat on a take at 120 under a master at 100: the short rounds are a quarter of the master's beat
// each, not a rounded number of frames, so they stay on its bars too.
void shortRoundsFollowTheTempo()
{
    Bench b;
    b.runUntil(10000 + 5 * 22050 + 300);
    CHECK(b.bank.arm(0, b.take.data(), 44100 * 20, b.at));
    b.runUntil(10000 + 13 * 22050);
    b.masterFpb = Bench::kFpb * 120.0 / 100.0;
    b.deckZero = 10000 + 16 * 22050;
    engine::TakeControls k;
    k.lengthQuarters = 1;
    b.bank.setControls(0, k);
    b.runUntil(static_cast<std::uint64_t>(b.deckZero + 8 * b.masterFpb));
    (void)b.events();
    b.runUntil(static_cast<std::uint64_t>(b.deckZero + 400 * b.masterFpb));
    CHECK(realigned(b) == 0);
    CHECK(clicksOnBars(b, 90, 100) == 10);
}

// TEMPO MATCH HALF/DOUBLE: a take cut at 120 under a master at 230 is counted at double, 8 beats at 240, from its
// launch. The master moving to 160, where its own tempo would be nearer, keeps the choice. Launched again from its
// top, it is counted at its own tempo. NORMAL never counts it anew.
void halfDouble()
{
    for (const bool on : {true, false})
    {
        Bench b;
        engine::TakeSettings s;
        s.halfDouble = on;
        b.bank.setSettings(s);
        b.masterFpb = Bench::kFpb * 120.0 / 230.0;
        b.runUntil(10000 + 5 * 22050 + 300);
        CHECK(b.bank.arm(0, b.take.data(), 44100 * 20, b.at));
        b.runUntil(10000 + 13 * 22050); // cut
        auto i = b.bank.info(0);
        CHECK(i.state == engine::TakeState::Playing);
        CHECK(on ? i.tempoScale == 2.0f && i.beats == 8 : i.tempoScale == 1.0f && i.beats == 4);
        CHECK(i.cutBeats == 4); // as cut, for the history and the sessions
        b.runUntil(10000 + 20 * 22050);
        CHECK(near(b.bank.info(0).rate, on ? 230.0 / 240.0 : 230.0 / 120.0, 0.01));
        // The master moves to 160: the choice stays
        b.deckZero =
            std::floor((static_cast<double>(b.at) - b.deckZero) / (4 * b.masterFpb) + 1) * 4 * b.masterFpb + b.deckZero;
        b.masterFpb = Bench::kFpb * 120.0 / 160.0;
        b.runUntil(static_cast<std::uint64_t>(b.deckZero + 16 * b.masterFpb));
        i = b.bank.info(0);
        CHECK(on ? i.tempoScale == 2.0f && i.beats == 8 : i.tempoScale == 1.0f);
        CHECK(near(i.rate, on ? 160.0 / 240.0 : 160.0 / 120.0, 0.01));
        // Started from its top on the next bar: a launch that counts it anew
        b.bank.toggleMain(0);
        b.runUntil(static_cast<std::uint64_t>(b.deckZero + 48 * b.masterFpb));
        i = b.bank.info(0);
        CHECK(i.onMain && i.tempoScale == 1.0f && i.beats == 4);
        CHECK(near(i.rate, 160.0 / 120.0, 0.01));
        // A knob turned in the old count, as it launched: moved to the new count, the same audio
        engine::TakeControls k;
        k.lengthQuarters = 8;     // 2 of its 8 beats at double
        k.start16 = on ? 64 : 32; // from the take's middle
        b.bank.setControls(0, k, on ? 8 : 4);
        b.runUntil(static_cast<std::uint64_t>(b.deckZero + 50 * b.masterFpb));
        i = b.bank.info(0);
        CHECK(near(i.roundBeats, on ? 1.0 : 2.0, 1e-3)); // 1 beat of 4 at its own tempo: the same audio
        CHECK(near(i.roundStart, 0.5, 1e-3));            // from the take's middle, as meant
    }
}

void cancel()
{
    Bench b;
    b.runUntil(10000 + 2 * 22050);
    b.bank.arm(3, b.take.data(), 44100 * 20, b.at);
    b.bank.cancel(3); // armed
    CHECK(b.bank.info(3).state == engine::TakeState::Empty);
    b.bank.arm(3, b.take.data(), 44100 * 20, b.at);
    b.runUntil(10000 + 5 * 22050);
    CHECK(b.bank.info(3).state == engine::TakeState::Recording);
    b.bank.cancel(3); // recording
    CHECK(b.bank.info(3).state == engine::TakeState::Empty);
    const auto ev = b.events();
    CHECK(ev.size() == 3 && ev[0].kind == engine::TakeEvent::Kind::Cancelled &&
          ev[2].kind == engine::TakeEvent::Kind::Cancelled);
    b.runUntil(10000 + 12 * 22050);
    CHECK(b.bank.info(3).state == engine::TakeState::Empty);
    b.bank.toggleMain(3); // nothing to start
    CHECK(! b.bank.info(3).startWait);
}

void waitsForTheDeck()
{
    Bench b;
    b.playing = false;
    b.runUntil(30000);
    b.bank.arm(1, b.take.data(), 44100 * 20, b.at);
    b.runUntil(100000);
    CHECK(b.bank.info(1).state == engine::TakeState::Armed && b.bank.info(1).waiting);
    b.playing = true;
    b.runUntil(10000 + 5 * 22050);
    CHECK(b.bank.info(1).state == engine::TakeState::Recording);
}

void offsetAndGrace()
{
    Bench b;
    engine::TakeSettings s;
    s.offsetFrames = 100;
    s.graceFrames = 2000;
    b.bank.setSettings(s);
    b.runUntil(10000 + 4 * 22050 + 1000); // 1000 frames after a downbeat: within the grace
    b.bank.arm(0, b.take.data(), 44100 * 20, b.at);
    b.runUntil(10000 + 9 * 22050);
    CHECK(b.bank.info(0).state == engine::TakeState::Playing);
    // Cut 100 frames late: the downbeat's click is 100 frames before the end of the round.
    const float* t = b.bank.frames(0);
    CHECK(near(t[2 * (4 * 22050 - 100)], 1.0f) && t[0] == 0.0f);
}

// The takes share one copying budget a period: two retro takes asked in one period, then the period played, copy no
// more than it between them, command and processing together. They are whole a few periods later.
void copyBudget()
{
    Bench b;
    b.runUntil(10000 + 9 * 22050 + 500);
    std::vector<float> second(2 * 44100 * 20);
    b.bank.startPeriod();
    CHECK(b.bank.retro(0, b.take.data(), 44100 * 20, b.ring) && b.bank.retro(1, second.data(), 44100 * 20, b.ring));
    std::vector<float> l(256), r(256);
    b.bank.process(b.ring, b.at, 256, l.data(), r.data());
    const auto copied = [&](int slot)
    {
        const auto i = b.bank.info(slot);
        return static_cast<double>(i.progress) * 4 * 22050;
    };
    CHECK(copied(0) + copied(1) <= engine::kCopyFramesPerPeriod + 1);
    b.runUntil(b.at + 20 * 256);
    CHECK(b.bank.info(0).state == engine::TakeState::Playing && b.bank.info(1).state == engine::TakeState::Playing);
    // Each recorded take has an id of its own
    CHECK(b.bank.info(0).id != 0 && b.bank.info(1).id != 0 && b.bank.info(0).id != b.bank.info(1).id);
    CHECK(b.bank.info(2).id == 0);
}

// Two long retro takes asked on the same bar, near the end of what the ring holds: they share each period's copying,
// so the second never waits until its oldest frames are gone
void sharedBudget()
{
    Bench b;
    b.ring.attach(b.storage.data(), 44100 * 17);
    engine::TakeSettings s;
    s.lengthBeats = 32;
    s.learnLength = false;
    b.bank.setSettings(s);
    b.runUntil(10000 +
               static_cast<std::uint64_t>(37.9 * 22050)); // 32 beats that ended on beat 36, a few periods from going
    std::vector<float> second(2 * 44100 * 20);
    b.events();
    b.bank.startPeriod();
    CHECK(b.bank.retro(0, b.take.data(), 44100 * 20, b.ring) && b.bank.retro(1, second.data(), 44100 * 20, b.ring));
    b.runUntil(b.at + 120 * 256);
    for (const auto& e : b.events())
        CHECK(e.kind != engine::TakeEvent::Kind::Lost);
    CHECK(b.bank.info(0).state == engine::TakeState::Playing && b.bank.info(1).state == engine::TakeState::Playing);
}

void retro()
{
    Bench quiet; // no beats from the deck
    quiet.playing = false;
    quiet.runUntil(100000);
    CHECK(quiet.bank.retroRange(44100 * 20, quiet.ring).why == 0);
    CHECK(! quiet.bank.retro(0, quiet.take.data(), 44100 * 20, quiet.ring));
    auto ev = quiet.events();
    CHECK(ev.size() == 1 && ev[0].kind == engine::TakeEvent::Kind::Refused && ev[0].value == 0);

    Bench b;
    b.runUntil(10000 + 3 * 22050); // the ring does not reach a bar back from the last downbeat
    CHECK(b.bank.retroRange(44100 * 20, b.ring).why == 1);
    CHECK(! b.bank.retro(0, b.take.data(), 44100 * 20, b.ring));
    ev = b.events();
    CHECK(ev.size() == 1 && ev[0].kind == engine::TakeEvent::Kind::Refused && ev[0].value == 1);
    CHECK(b.bank.info(0).state == engine::TakeState::Empty);

    // In beat 2 of bar 3: the bar that ended on the last downbeat, beats 4 to 7.
    b.runUntil(10000 + 9 * 22050 + 500);
    {
        // What the screen shades is what the take then takes: beats 4 to 8
        const auto r = b.bank.retroRange(44100 * 20, b.ring);
        CHECK(r.why == -1 && r.beats == 4 && r.startFrame == 10000 + 4 * 22050 && r.endFrame == 10000 + 8 * 22050);
    }
    {
        // The beats it is asked for, at the tempo they had
        const auto range = [&b](double from, double to, int beats)
        { return b.bank.retroRange(44100 * 20, b.ring, engine::RetroSpan{{from, 2, 6}, to, beats}); };
        const double from = 10000 + 2 * 22050;
        const auto r = range(from, from + 4 * 24000, 4);
        CHECK(r.why == -1 && r.start.barBeat == 2 && r.start.trackBeat == 6 && r.beats == 4);
        CHECK(r.startFrame == 10000 + 2 * 22050 && r.endFrame == r.startFrame + 4 * 24000 && r.framesPerBeat == 24000);
        // Not before the ring, not what is still to come, not more than the pad holds
        CHECK(range(-22050, from, 4).why == 1);
        CHECK(range(from, 10000 + 12 * 22050, 4).why == 1);
        CHECK(b.bank.retroRange(22050 * 2, b.ring, engine::RetroSpan{{from, 1, 0}, from + 4 * 22050, 4}).why == 1);
    }
    CHECK(b.bank.retro(0, b.take.data(), 44100 * 20, b.ring));
    ev = b.events();
    CHECK(ev.size() == 1 && ev[0].kind == engine::TakeEvent::Kind::Started && ev[0].value == 1);
    for (int i = 0; i < 8; ++i)
        b.period();
    CHECK(b.bank.info(0).state == engine::TakeState::Playing && b.bank.info(0).beats == 4);
    const float* t = b.bank.frames(0);
    CHECK(near(t[0], 1.0f) && near(t[2 * 22050], 0.5f) && near(t[2 * 3 * 22050], 0.5f));
    CHECK(t[2 * 22049] == 0.0f && t[2 * 22051] == 0.0f);
    // And plays in time with the deck at once.
    b.runUntil(10000 + 13 * 22050);
    const auto downbeat = static_cast<std::size_t>(10000 + 12 * 22050);
    CHECK(near(b.tappedL[downbeat], 1.0f, 1e-3) && near(b.tappedL[downbeat + 22050], 0.5f, 1e-3));

    // The deck paused and started again: only what it played since.
    b.playing = false;
    b.runUntil(10000 + 18 * 22050);
    b.playing = true;
    b.runUntil(10000 + 21 * 22050);
    b.events();
    CHECK(b.bank.retroRange(44100 * 20, b.ring).why == 2);
    CHECK(! b.bank.retro(1, b.take.data(), 44100 * 20, b.ring));
    ev = b.events();
    CHECK(ev.size() == 1 && ev[0].kind == engine::TakeEvent::Kind::Refused && ev[0].value == 2);
    b.runUntil(10000 + 24 * 22050 + 300);
    CHECK(b.bank.retro(1, b.take.data(), 44100 * 20, b.ring));
}

// A bar of the past, kept after the tempo went up: it plays on the beat the deck is on, not where its own tempo
// would have been by now.
// `stops`: the input stops while the take is copied
void retroAfterTheTempoMoved(bool stops)
{
    Bench b;
    b.runUntil(10000 + 8 * 22050);
    b.deckZero = 10000 + 8 * Bench::kFpb - 8 * 20045.0; // beat 8 stays, and 132 BPM from there
    b.fpb = 20045.0;
    b.runUntil(static_cast<std::uint64_t>(b.deckZero + 20.3 * b.fpb));
    b.events();
    engine::RetroSpan span{{10000 + 4 * Bench::kFpb, 1, 5}, 10000 + 8 * Bench::kFpb, 4};
    span.lastFrame = b.deckZero + 20 * b.fpb;
    span.after = 12;
    CHECK(b.bank.retro(0, b.take.data(), 44100 * 20, b.ring, false, span));
    if (stops)
        b.bank.setGrid({});
    b.runUntil(static_cast<std::uint64_t>(b.deckZero + 30 * b.fpb));
    CHECK(b.bank.info(0).state == engine::TakeState::Playing);
    const auto loudest = [&b](int beat)
    {
        const auto at = static_cast<std::size_t>(b.deckZero + beat * b.fpb);
        return *std::max_element(b.tappedL.begin() + static_cast<std::ptrdiff_t>(at - 200),
                                 b.tappedL.begin() + static_cast<std::ptrdiff_t>(at + 200));
    };
    CHECK(loudest(24) > 1.5f * loudest(25) && loudest(28) > 1.5f * loudest(27) && loudest(25) > 0.2f);
}

// A new take over one MAIN can spare: the old one stays until the new one is whole, and for good when it is refused.
// Never over one just sent to MAIN.
void overASpareTake()
{
    constexpr std::uint32_t kRoom = 44100 * 20;
    using S = engine::TakeState;
    Bench b;
    std::vector<float> second(2 * kRoom);
    b.runUntil(10000 + 9 * 22050 + 500);
    CHECK(b.bank.retro(0, b.take.data(), kRoom, b.ring));
    for (int i = 0; i < 8; ++i)
        b.period();
    const auto old = b.bank.info(0);
    CHECK(old.state == S::Playing && ! old.onMain);
    b.events();

    b.bank.toggleMain(0); // launched, and asked to give way before anything plays
    b.events();
    CHECK(! b.bank.retro(0, second.data(), kRoom, b.ring, true));
    CHECK(! b.bank.arm(0, second.data(), kRoom, b.at, false, true));
    auto ev = b.events();
    CHECK(ev.size() == 2 && ev[0].kind == engine::TakeEvent::Kind::Refused && ev[0].value == engine::kRefusedOnMain &&
          ev[1].value == engine::kRefusedOnMain);
    CHECK(b.bank.info(0).startWait && b.bank.info(0).id == old.id);
    b.bank.toggleMain(0); // undone
    b.events();

    b.playing = false; // the deck stops: refused, and the take is still there
    b.runUntil(10000 + 12 * 22050);
    CHECK(! b.bank.retro(0, second.data(), kRoom, b.ring, true));
    CHECK(b.bank.info(0).id == old.id && b.bank.info(0).next == S::Empty);

    b.playing = true;
    b.runUntil(10000 + 21 * 22050);
    CHECK(b.bank.retro(0, second.data(), kRoom, b.ring, true));
    CHECK(b.bank.info(0).id == old.id && b.bank.info(0).next == S::Recording);
    for (int i = 0; i < 16; ++i)
        b.period();
    const auto now = b.bank.info(0);
    CHECK(now.state == S::Playing && now.id != old.id && now.buffer == second.data());
    CHECK(! now.onMain && ! now.startWait); // it plays once launched

    // Asked for by its own pad: it gives way on MAIN too, once the new one is whole
    b.bank.toggleMain(0);
    b.runUntil(10000 + 25 * 22050 + 500);
    CHECK(b.bank.info(0).onMain);
    CHECK(b.bank.retro(0, b.take.data(), kRoom, b.ring));
    for (int i = 0; i < 16; ++i)
        b.period();
    CHECK(b.bank.info(0).id != now.id && b.bank.info(0).onMain && b.bank.info(0).buffer == b.take.data());
    b.bank.toggleMain(0);
    b.runUntil(10000 + 29 * 22050 + 500);
    CHECK(! b.bank.info(0).onMain);
    CHECK(b.bank.retro(0, second.data(), kRoom, b.ring, true));
    for (int i = 0; i < 16; ++i)
        b.period();
    const auto third = b.bank.info(0);

    // Launched while its replacement records: it stays, and nothing unheard goes to MAIN
    b.events();
    CHECK(b.bank.retro(0, b.take.data(), kRoom, b.ring, true));
    b.bank.toggleMain(0);
    for (int i = 0; i < 16; ++i)
        b.period();
    ev = b.events();
    const auto is = [](engine::TakeEvent::Kind k) { return [k](const engine::TakeEvent& e) { return e.kind == k; }; };
    CHECK(std::ranges::count_if(ev, is(engine::TakeEvent::Kind::Refused)) == 1);
    CHECK(std::ranges::count_if(ev, is(engine::TakeEvent::Kind::Finished)) == 0);
    CHECK(b.bank.info(0).id == third.id && b.bank.info(0).next == S::Empty && b.bank.info(0).startWait);

    // Stopped with STOP, then replaced: PLAY does not start the new one
    b.runUntil(10000 + 33 * 22050);
    CHECK(b.bank.info(0).onMain);
    b.bank.stop();
    b.runUntil(10000 + 37 * 22050);
    CHECK(! b.bank.info(0).onMain);
    CHECK(b.bank.retro(0, b.take.data(), kRoom, b.ring, true));
    for (int i = 0; i < 16; ++i)
        b.period();
    CHECK(b.bank.info(0).id != now.id);
    b.bank.play();
    CHECK(! b.bank.info(0).startWait);
}

// The first round after a cut sits on the deck's grid at once, armed or retro, with the unit's latencies (in 256
// frames, out 768) and an offset: the deck's downbeat leaves the outputs a round trip before it reaches LINE IN again,
// and the next bar finds nothing to move.
void firstRoundOnTheGrid(int periodFrames, bool retroTake)
{
    Bench b;
    b.periodFrames = periodFrames;
    engine::TakeSettings s;
    s.roundTripFrames = 256 + 768;
    s.offsetFrames = 300;
    b.bank.setSettings(s);
    b.runUntil(10000 + 9 * 22050 + 700);
    if (retroTake)
        CHECK(b.bank.retro(0, b.take.data(), 44100 * 20, b.ring));
    else
        CHECK(b.bank.arm(0, b.take.data(), 44100 * 20, b.at));
    b.runUntil(10000 + 25 * 22050 + 4000);
    CHECK(b.bank.info(0).state == engine::TakeState::Playing);
    // The round trip: an output frame is heard when LINE IN reaches frame + roundTrip. The cut is 300 frames late, so
    // the take's downbeat click is 300 frames before the end of its round.
    for (int bar = 5; bar <= 6; ++bar)
    {
        const auto heard = static_cast<std::size_t>(10000 + 4 * bar * 22050 - s.roundTripFrames);
        CHECK(near(b.tappedL[heard], 1.0f, 1e-3) && near(b.tappedL[heard + 22050], 0.5f, 1e-3));
    }
    for (const auto& e : b.events())
        CHECK(e.kind != engine::TakeEvent::Kind::Realigned);
}

// A deck's packets as they come on the unit: the downbeat that ends a take sent again with a beat count one off, and
// later downbeats up to 6 ms early or late. The take stays where it was cut: nothing moves.
void staysThroughBadPackets()
{
    Bench b;
    b.runUntil(10000 + 3 * 22050);
    b.bank.arm(0, b.take.data(), 44100 * 20, b.at);
    b.runUntil(10000 + 8 * 22050 + 2000);
    CHECK(b.bank.info(0).state == engine::TakeState::Playing);
    engine::Grid g;
    g.valid = true;
    g.framesPerBeat = Bench::kFpb;
    g.anchor = {10000 + 8 * 22050 + 3, 1, 10}; // beat 9 of the track, counted as 10
    b.send(g);
    b.bank.process(b.ring, b.at, 0, nullptr, nullptr);
    for (int bar = 3; bar <= 8; ++bar)
    {
        b.runUntil(static_cast<std::uint64_t>(10000 + 4 * bar * 22050 - 600));
        g.anchor = {10000 + 4.0 * bar * 22050 + (bar % 2 == 0 ? 265 : -265), 1,
                    static_cast<std::uint32_t>(4 * bar + 1)};
        b.send(g);
        b.bank.process(b.ring, b.at, 0, nullptr, nullptr);
    }
    for (const auto& e : b.events())
        CHECK(e.kind != engine::TakeEvent::Kind::Realigned);
}

void loopFromTheDeck()
{
    Bench b;
    b.runUntil(10000 + 2 * 22050);
    engine::TakeSettings s;
    s.lengthBeats = 2;
    b.bank.setSettings(s);
    b.bank.arm(0, b.take.data(), 44100 * 20, b.at);
    b.runUntil(10000 + 3 * 22050);
    // The grid with the deck's loop of 8: the take is 8 beats, whatever the chosen length.
    engine::Grid g;
    g.valid = true;
    g.framesPerBeat = Bench::kFpb;
    g.anchor = {10000 + 4 * 22050, 1, 5};
    g.loopBeats = 8;
    g.loopFirst = 5;
    b.bank.setGrid(g);
    b.bank.process(b.ring, b.at, 0, nullptr, nullptr);
    CHECK(b.bank.info(0).state == engine::TakeState::Recording);
    CHECK(b.bank.info(0).beats == 8);
    // Set by hand, the length wins over the loop, and the take starts on the grid's boundary
    b.bank.cancel(0);
    s.learnLength = false;
    b.bank.setSettings(s);
    b.bank.arm(0, b.take.data(), 44100 * 20, b.at);
    b.bank.process(b.ring, b.at, 0, nullptr, nullptr);
    CHECK(b.bank.info(0).state == engine::TakeState::Recording && b.bank.info(0).beats == 2);
    // Learnt again: the loop's 8
    b.bank.cancel(0);
    s.learnLength = true;
    b.bank.setSettings(s);
    b.bank.arm(0, b.take.data(), 44100 * 20, b.at);
    b.bank.process(b.ring, b.at, 0, nullptr, nullptr);
    CHECK(b.bank.info(0).beats == 8);
    // Too long for its buffer: halved until it fits.
    b.bank.cancel(0);
    b.bank.arm(0, b.take.data(), 22050 * 5, b.at);
    b.bank.process(b.ring, b.at, 0, nullptr, nullptr);
    CHECK(b.bank.info(0).beats == 4);
}

float loudest(const std::vector<float>& v, double from, double to)
{
    float m = 0;
    for (auto i = static_cast<std::size_t>(from); i < static_cast<std::size_t>(to) && i < v.size(); ++i)
        m = std::max(m, std::fabs(v[i]));
    return m;
}

// A pad starts a take from its top on the master's next bar and stops it on the bar after. A second press while it
// waits undoes it. STOP stops the takes on MAIN on the next bar, a second STOP at once, and PLAY starts them again
// from their top. A new take waits for its pad.
void transport()
{
    Bench b;
    using Tr = engine::Transport;
    const auto at = [](double beat) { return 10000 + beat * 22050; };
    const auto main = [&](double from, double to) { return loudest(b.mainL, at(from), at(to)); };
    b.runUntil(10000 + 3 * 22050);
    b.bank.arm(0, b.take.data(), 44100 * 20, b.at);
    b.runUntil(10000 + 9 * 22050);
    auto i = b.bank.info(0);
    CHECK(! i.onMain && b.bank.transport() == Tr::Stopped);
    // Started at 9: waits, then plays from its top on the bar at 12
    b.bank.toggleMain(0);
    CHECK(b.bank.info(0).startWait && b.bank.transport() == Tr::Starting);
    b.runUntil(10000 + 13.5 * 22050);
    i = b.bank.info(0);
    CHECK(i.onMain && ! i.startWait && b.bank.transport() == Tr::Playing);
    CHECK(main(9, 11.95) == 0.0f &&
          near(b.mainL[static_cast<std::size_t>(at(12))], 1.0f / engine::kLaunchFadeFrames, 1e-4) &&
          main(12.9, 13.1) > 0.4f);
    // STOP at 13.5: off MAIN on the bar at 16, its clock going on
    b.bank.stop();
    CHECK(b.bank.info(0).stopWait);
    b.runUntil(10000 + 16.5 * 22050);
    CHECK(main(14.9, 15.1) > 0.4f && main(16.05, 16.5) == 0.0f && ! b.bank.info(0).onMain);
    CHECK(b.bank.transport() == Tr::Stopped && loudest(b.tappedL, at(15.9), at(16.1)) > 0.4f);
    // PLAY: what STOP stopped, from its top on the next bar
    b.bank.play();
    CHECK(b.bank.transport() == Tr::Starting);
    b.runUntil(10000 + 20.5 * 22050);
    CHECK(main(16.5, 19.95) == 0.0f &&
          near(b.mainL[static_cast<std::size_t>(at(20))], 1.0f / engine::kLaunchFadeFrames, 1e-4));
    // STOP twice: at once
    b.bank.stop();
    b.bank.stop();
    b.runUntil(10000 + 21.5 * 22050);
    CHECK(main(20.55, 21.5) == 0.0f && b.bank.transport() == Tr::Stopped);
    // Started, then pressed again before its bar: undone
    b.bank.toggleMain(0);
    b.bank.toggleMain(0);
    b.runUntil(10000 + 25 * 22050);
    CHECK(main(21.5, 25) == 0.0f && ! b.bank.info(0).onMain && ! b.bank.info(0).startWait);
    // Playing, stopped, then pressed again before its bar: it plays on
    b.bank.toggleMain(0);
    b.runUntil(10000 + 29 * 22050);
    b.bank.toggleMain(0);
    CHECK(b.bank.info(0).stopWait);
    b.bank.toggleMain(0);
    b.runUntil(10000 + 33 * 22050);
    CHECK(b.bank.info(0).onMain && near(b.mainL[static_cast<std::size_t>(at(32))], 1.0f, 1e-3));
}

// PLAY while a take plays pauses: MAIN is muted, the take runs on on the master's bars. PLAY again unmutes it at once
// where it is then, as if never paused. Paused, STOP stops at once.
void pauses()
{
    Bench b;
    b.runUntil(10000 + 3 * 22050);
    b.bank.arm(0, b.take.data(), 44100 * 20, b.at);
    b.runUntil(10000 + 9 * 22050);
    b.bank.toggleMain(0); // on MAIN at its top at 12
    b.runUntil(10000 + 13.5 * 22050);
    b.bank.play();
    CHECK(b.bank.transport() == engine::Transport::Paused);
    b.runUntil(10000 + 16.25 * 22050);
    CHECK(loudest(b.mainL, 10000 + 13.6 * 22050, 10000 + 16.2 * 22050) == 0.0f);
    b.bank.play(); // at 16.25: its top was at 16, so beat 2 of its round comes at 17
    CHECK(b.bank.transport() == engine::Transport::Playing);
    b.runUntil(10000 + 30 * 22050);
    const auto at = [](double beat) { return static_cast<std::size_t>(10000 + beat * 22050); };
    const auto around = [&](double beat)
    { return loudest(b.mainL, 10000 + (beat - 0.05) * 22050, 10000 + (beat + 0.05) * 22050); };
    CHECK(near(around(17), 0.5f, 1e-3) && near(b.mainL[at(20)], 1.0f, 1e-3) && near(b.mainL[at(28)], 1.0f, 1e-3));
    CHECK(around(16.75) == 0.0f);
    for (const auto& e : b.events())
        CHECK(e.kind != engine::TakeEvent::Kind::Realigned);
    // Paused, STOP stops at once. PLAY then starts it from its top on the next bar
    b.bank.play();
    b.bank.stop();
    CHECK(b.bank.transport() == engine::Transport::Stopped && ! b.bank.info(0).onMain);
    b.runUntil(10000 + 30.5 * 22050);
    b.bank.play();
    CHECK(b.bank.transport() == engine::Transport::Starting);
    b.runUntil(10000 + 34 * 22050);
    CHECK(loudest(b.mainL, 10000 + 30.1 * 22050, 10000 + 31.95 * 22050) == 0.0f &&
          near(b.mainL[at(32)], 1.0f / engine::kLaunchFadeFrames, 1e-4));
}

// A pad with a take records a new one beside it: the old one plays on until the new one is whole, then the new one
// plays where it played, on MAIN as it was. Cancelled, the old one stays.
void rerecord()
{
    Bench b;
    const auto at = [](double beat) { return static_cast<std::size_t>(10000 + beat * 22050); };
    b.runUntil(10000 + 3 * 22050);
    b.bank.arm(0, b.take.data(), 44100 * 20, b.at);
    b.runUntil(10000 + 9 * 22050);
    b.bank.toggleMain(0); // on MAIN from 12
    b.runUntil(10000 + 13 * 22050);
    // A new take, in another buffer
    std::vector<float> second(2 * 44100 * 20);
    CHECK(b.bank.arm(0, second.data(), 44100 * 20, b.at));
    CHECK(b.bank.info(0).next == engine::TakeState::Armed && b.bank.info(0).onMain);
    b.runUntil(10000 + 17 * 22050);
    CHECK(b.bank.info(0).next == engine::TakeState::Recording && b.bank.frames(0) == b.take.data());
    CHECK(near(b.mainL[at(16)], 1.0f, 1e-3)); // the old one plays on
    b.events();
    b.runUntil(10000 + 21.5 * 22050);
    const auto i = b.bank.info(0);
    CHECK(b.bank.frames(0) == second.data() && i.next == engine::TakeState::Empty && i.onMain);
    CHECK(near(b.mainL[at(20)], 1.0f, 1e-3) && near(b.mainL[at(21)], 0.5f, 1e-3)); // in the deck's phase
    bool finished = false;
    for (const auto& e : b.events())
        finished = finished || e.kind == engine::TakeEvent::Kind::Finished;
    CHECK(finished);
    // Another, cancelled: the take stays
    CHECK(b.bank.arm(0, b.take.data(), 44100 * 20, b.at));
    b.bank.cancel(0);
    CHECK(b.bank.info(0).state == engine::TakeState::Playing && b.bank.info(0).next == engine::TakeState::Empty);
    CHECK(b.bank.frames(0) == second.data());
}

// The transport's corners: a pad's own stop is not STOP's, a delete ends a pause and forgets the take for PLAY, a
// new take never goes over the one playing, and a new master's bar gone by is not the bar a launch waits for.
void transportCorners()
{
    using Tr = engine::Transport;
    const auto at = [](double beat) { return static_cast<std::size_t>(10000 + beat * 22050); };
    {
        Bench b;
        b.runUntil(at(3));
        b.bank.arm(0, b.take.data(), 44100 * 20, b.at);
        std::vector<float> other(2 * 44100 * 20);
        b.bank.arm(1, other.data(), 44100 * 20, b.at);
        b.runUntil(at(9));
        b.bank.toggleMain(0);
        b.bank.toggleMain(1);
        b.runUntil(at(13.5)); // both on MAIN from 12
        b.bank.toggleMain(0); // pad 1 stops on the bar
        b.bank.stop();        // the first STOP: on the bar too, not at once
        CHECK(b.bank.stopping());
        CHECK(b.bank.info(1).stopWait && b.bank.info(1).onMain);
        b.runUntil(at(15.5));
        CHECK(loudest(b.mainL, at(14.9), at(15.1)) > 0.4f);
        b.runUntil(at(16.5));
        CHECK(b.bank.transport() == Tr::Stopped);
        CHECK(std::fabs(b.mainL[at(16)]) < 0.01f); // faded out by the bar: its hit stays out
        // A pad's own stop pending, PLAY pauses, the stop stays
        b.bank.toggleMain(1);
        b.runUntil(at(21));
        b.bank.toggleMain(1);
        b.bank.play();
        CHECK(b.bank.transport() == Tr::Paused && b.bank.info(1).stopWait);
        // Paused, the last take deleted: no pause left for the next
        b.bank.clear(1);
        b.runUntil(at(22));
        CHECK(b.bank.transport() != Tr::Paused);
        b.bank.toggleMain(0);
        b.runUntil(at(25));
        CHECK(loudest(b.mainL, at(24.9), at(25.1)) > 0.4f);
    }
    {
        // STOP, then the take deleted and a new one on its pad: PLAY does not start it
        Bench b;
        b.runUntil(at(3));
        b.bank.arm(0, b.take.data(), 44100 * 20, b.at);
        b.runUntil(at(9));
        b.bank.toggleMain(0);
        b.runUntil(at(13));
        b.bank.stop();
        b.bank.stop();
        b.bank.clear(0);
        b.runUntil(at(14));
        std::vector<float> other(2 * 44100 * 20);
        CHECK(b.bank.arm(0, other.data(), 44100 * 20, b.at));
        b.runUntil(at(21));
        CHECK(b.bank.info(0).state == engine::TakeState::Playing);
        b.bank.play();
        CHECK(! b.bank.info(0).startWait && b.bank.transport() == Tr::Stopped);
    }
    {
        // Re-recorded: a new take in the buffer now playing is refused
        Bench b;
        b.runUntil(at(3));
        b.bank.arm(0, b.take.data(), 44100 * 20, b.at);
        b.runUntil(at(9));
        std::vector<float> second(2 * 44100 * 20);
        CHECK(b.bank.arm(0, second.data(), 44100 * 20, b.at));
        b.runUntil(at(17.5));
        CHECK(b.bank.frames(0) == second.data());
        CHECK(! b.bank.arm(0, second.data(), 44100 * 20, b.at));
    }
    {
        // A launch asked at 9.5 for the bar at 12, then a new master whose bar was at 10: it waits for 14
        Bench b;
        b.runUntil(at(3));
        b.bank.arm(0, b.take.data(), 44100 * 20, b.at);
        b.runUntil(at(9.5));
        b.bank.toggleMain(0);
        b.runUntil(at(10.5));
        b.masterShift = 2;
        b.runUntil(at(15.5));
        CHECK(loudest(b.mainL, at(10.5), at(13.95)) == 0.0f &&
              near(b.mainL[at(14)], 1.0f / engine::kLaunchFadeFrames, 1e-4) && near(b.mainL[at(15)], 0.5f, 1e-3));
    }
    {
        // Launched from silence: a short fade in on the bar, full from the next beat
        Bench b;
        b.runUntil(at(3));
        b.bank.arm(0, b.take.data(), 44100 * 20, b.at);
        b.runUntil(at(9));
        b.bank.toggleMain(0);
        b.runUntil(at(13.5));
        const auto top = at(12);
        CHECK(std::fabs(b.mainL[top]) < 0.1f && near(b.mainL[at(13)], 0.5f, 1e-3));
        CHECK(loudest(b.mainL, static_cast<double>(top) - 64, static_cast<double>(top)) == 0.0f);
    }
}

// A take's events come after the snapshot that shows it: when Finished is read, the snapshot has the take whole, its
// new frames in place. A re-record swaps in a new take of another length, the case where a stale snapshot misleads.
void eventsAfterTheSnapshot()
{
    Bench b;
    base::rt::TripleBuffer<engine::TakesSnapshot> snapshot;
    engine::TakeEvents events;
    const auto at = [](double beat) { return static_cast<std::uint64_t>(10000 + beat * 22050); };
    int finished = 0;
    std::vector<float> second(2 * 44100 * 20);
    bool rearmed = false;
    while (b.at < at(26))
    {
        b.period();
        engine::publishTakes(b.bank, snapshot, events, [](engine::TakesSnapshot&) {});
        for (engine::TakeEvent e; events.pop(e);)
            if (e.kind == engine::TakeEvent::Kind::Finished && e.slot == 0)
            {
                const auto& i = snapshot.read().takes[0];
                CHECK(i.state == engine::TakeState::Playing && i.beats == static_cast<int>(e.value) &&
                      i.next == engine::TakeState::Empty);
                CHECK(b.bank.frames(0) == (finished == 0 ? b.take.data() : second.data()));
                ++finished;
            }
        if (b.at >= at(3) && b.bank.info(0).state == engine::TakeState::Empty)
            b.bank.arm(0, b.take.data(), 44100 * 20, b.at);
        if (! rearmed && finished == 1) // again, 8 beats this time
        {
            engine::TakeSettings s;
            s.lengthBeats = 8;
            b.bank.setSettings(s);
            rearmed = b.bank.arm(0, second.data(), 44100 * 20, b.at);
        }
    }
    CHECK(finished == 2 && rearmed && b.bank.info(0).beats == 8);
}

// Cut on the input deck's bar, launched on the master's: a master whose bars fall on the input's beat 3.
void playsOnTheMastersBars()
{
    Bench b;
    b.masterShift = 2;
    b.runUntil(10000 + 3 * 22050);
    b.bank.arm(0, b.take.data(), 44100 * 20, b.at);
    b.runUntil(10000 + 8.5 * 22050);
    const float* t = b.bank.frames(0);
    CHECK(b.bank.info(0).state == engine::TakeState::Playing && near(t[0], 1.0f)); // cut on the input's bar at 4
    CHECK(b.bank.info(0).launchBeats < 0);
    b.runUntil(10000 + 12.5 * 22050);
    const auto at = [](double beat) { return static_cast<std::size_t>(10000 + beat * 22050); };
    // It plays on from its end in the input's phase: its top at 8 and 12, between the master's bars
    CHECK(near(b.tappedL[at(9)], 0.5f, 1e-3) && near(b.tappedL[at(12)], 1.0f, 1e-3) &&
          near(b.tappedL[at(11)], 0.5f, 1e-3));
    // Started: from its top on the master's next bar, at 14
    b.bank.toggleMain(0);
    CHECK(b.bank.info(0).startWait && b.bank.info(0).launchBeats > 0);
    b.runUntil(10000 + 17.5 * 22050);
    CHECK(b.bank.info(0).onMain && b.mainL[at(13)] == 0.0f &&
          near(b.mainL[at(14)], 1.0f / engine::kLaunchFadeFrames, 1e-4) && near(b.mainL[at(17)], 0.5f, 1e-3));
    // Stopped: off MAIN on the master's next bar, at 18, its clock going on from its top at 14, 18 and 22
    b.events();
    b.bank.toggleMain(0);
    b.runUntil(10000 + 22.5 * 22050);
    CHECK(! b.bank.info(0).onMain && ! b.bank.info(0).stopWait);
    auto ev = b.events();
    CHECK(! ev.empty() && ev[0].kind == engine::TakeEvent::Kind::OnAir && ev[0].value == 0);
    CHECK(b.mainL[at(19)] == 0.0f);
    CHECK(near(b.tappedL[at(22)], 1.0f, 1e-3) && near(b.tappedL[at(20)], 0.5f, 1e-3));
    // The master's bars keep it there: nothing moves
    b.runUntil(10000 + 40 * 22050);
    for (const auto& e : b.events())
        CHECK(e.kind != engine::TakeEvent::Kind::Realigned);
}

// A take cut from a beat that is not a bar plays on from its end, a beat off the bar, and stays there.
void playsOnFromItsEnd()
{
    Bench b;
    engine::TakeSettings s;
    s.gridBeats = 1;
    b.bank.setSettings(s);
    b.runUntil(10000 + 4.5 * 22050);
    b.bank.arm(0, b.take.data(), 44100 * 20, b.at); // from beat 5 to 9
    b.runUntil(10000 + 30 * 22050);
    const auto at = [](double beat) { return static_cast<std::size_t>(10000 + beat * 22050); };
    CHECK(near(b.tappedL[at(10)], 0.5f, 1e-3) && near(b.tappedL[at(12)], 1.0f, 1e-3)); // the deck's downbeat at 8
    CHECK(near(b.tappedL[at(25)], 0.5f, 1e-3) && near(b.tappedL[at(28)], 1.0f, 1e-3));
    CHECK(b.mainL[at(12)] == 0.0f);
    for (const auto& e : b.events())
        CHECK(e.kind != engine::TakeEvent::Kind::Realigned);
}

// Another input deck: a retro take does not reach back into what LINE IN held before.
void retroAfterASwitch()
{
    Bench b;
    b.runUntil(10000 + 9 * 22050 + 500);
    b.deck = 2;
    b.period();
    b.events();
    CHECK(! b.bank.retro(0, b.take.data(), 44100 * 20, b.ring));
    const auto ev = b.events();
    CHECK(ev.size() == 1 && ev[0].kind == engine::TakeEvent::Kind::Refused && ev[0].value == 2);
    b.runUntil(10000 + 16 * 22050 + 500);
    CHECK(b.bank.retro(0, b.take.data(), 44100 * 20, b.ring));
    // The engine says where it was cut: the bar from 12 to 16, which ended about 600 frames ago
    CHECK(near(b.bank.info(0).cutAgoMs, (4 * 22050 + 628) * 1000.0 / 44100, 10));
}

// Another track on the same player, its first downbeat as the last one ended: a retro take does not reach back into
// the track before. A track the player does not name is taken as the same one.
void retroAfterATrackChange(std::uint64_t before, std::uint64_t after, bool refused)
{
    Bench b;
    b.track = before;
    b.runUntil(10000 + 9 * 22050 + 500);
    b.track = after;
    b.deckZero = static_cast<double>(b.at) + 100;
    b.runUntil(static_cast<std::uint64_t>(b.deckZero) + 500);
    b.events();
    CHECK(b.bank.retro(0, b.take.data(), 44100 * 20, b.ring) != refused);
    const auto ev = b.events();
    CHECK(! refused || (ev.size() == 1 && ev[0].kind == engine::TakeEvent::Kind::Refused && ev[0].value == 2));
    if (! refused)
        return;
    b.runUntil(static_cast<std::uint64_t>(b.deckZero + 4 * 22050) + 500);
    CHECK(b.bank.retro(0, b.take.data(), 44100 * 20, b.ring));
}

// OFFSET moves the cut 100 ms early: on the first downbeat after a change of track or deck, it would reach back into
// the audio from before the change. It is refused there, and taken from the next bar on.
void earlyOffsetAfterAChange(bool newDeck)
{
    Bench b;
    engine::TakeSettings s;
    s.offsetFrames = -4410;
    b.bank.setSettings(s);
    b.runUntil(10000 + 9 * 22050 + 500);
    if (newDeck)
        b.deck = 2;
    else
        b.track = 2;
    b.deckZero = static_cast<double>(b.at) + 100;
    b.runUntil(static_cast<std::uint64_t>(b.deckZero + 4 * 22050) + 500);
    b.events();
    CHECK(! b.bank.retro(0, b.take.data(), 44100 * 20, b.ring));
    const auto ev = b.events();
    CHECK(ev.size() == 1 && ev[0].kind == engine::TakeEvent::Kind::Refused && ev[0].value == 2);
    b.runUntil(static_cast<std::uint64_t>(b.deckZero + 8 * 22050) + 500); // the next bar
    CHECK(b.bank.retro(0, b.take.data(), 44100 * 20, b.ring));
}

// A track, a gap that names none (stopped, or playing a track it does not name), then a track again with OFFSET 100 ms
// early: another track is refused on its first bar, the same track is not.
void earlyOffsetAcrossAGap(bool stopped, std::uint64_t after, bool refused)
{
    Bench b;
    engine::TakeSettings s;
    s.offsetFrames = -4410;
    b.bank.setSettings(s);
    b.runUntil(10000 + 9 * 22050 + 500);
    if (stopped)
        b.playing = false;
    else
        b.track = 0;
    b.runUntil(b.at + 2 * 22050);
    b.playing = true;
    b.track = after;
    b.deckZero = static_cast<double>(b.at) + 100;
    b.runUntil(static_cast<std::uint64_t>(b.deckZero + 4 * 22050) + 500);
    b.events();
    CHECK(b.bank.retro(0, b.take.data(), 44100 * 20, b.ring) != refused);
    const auto ev = b.events();
    CHECK(! refused || (ev.size() == 1 && ev[0].kind == engine::TakeEvent::Kind::Refused && ev[0].value == 2));
}

// A start on the first beat of a bar, while the downbeat's packet comes again with its frame estimated anew: it waits
// for the next bar all the same.
void playWaitsForTheNextBar()
{
    Bench b;
    b.resend = true;
    b.runUntil(10000 + 3 * 22050);
    b.bank.arm(0, b.take.data(), 44100 * 20, b.at);
    b.runUntil(10000 + 12.3 * 22050);
    b.bank.toggleMain(0);
    CHECK(b.bank.transport() == engine::Transport::Starting);
    b.runUntil(10000 + 15.9 * 22050);
    CHECK(b.bank.transport() == engine::Transport::Starting);
    b.runUntil(10000 + 16.5 * 22050); // the packets put the bar 0.4 beat late
    CHECK(b.bank.transport() == engine::Transport::Playing);
}

// A bar that saw the take off and a bar after the deck paused do not agree: the move waits for the next bar.
void movesOnlyOnBarsInARow()
{
    Bench b;
    b.runUntil(10000 + 3 * 22050);
    b.bank.arm(0, b.take.data(), 44100 * 20, b.at);
    b.runUntil(10000 + 13 * 22050); // launched on the bar at 12
    b.playing = false;
    b.runUntil(10000 + 14 * 22050);
    b.deckZero += 3000;
    b.playing = true;
    b.runUntil(static_cast<std::uint64_t>(b.deckZero + 19 * 22050));
    b.events();
    b.playing = false;
    b.runUntil(static_cast<std::uint64_t>(b.deckZero + 27 * 22050));
    b.playing = true;
    b.runUntil(static_cast<std::uint64_t>(b.deckZero + 31 * 22050));
    CHECK(b.events().empty());
    b.runUntil(static_cast<std::uint64_t>(b.deckZero + 33 * 22050));
    const auto ev = b.events();
    CHECK(ev.size() == 1 && ev[0].kind == engine::TakeEvent::Kind::Realigned && near(ev[0].value, 3000, 1));
}

void followsTheBar()
{
    Bench b;
    b.runUntil(10000 + 3 * 22050);
    b.bank.arm(0, b.take.data(), 44100 * 20, b.at);
    b.runUntil(10000 + 13 * 22050); // launched on the bar at 12
    CHECK(b.bank.info(0).state == engine::TakeState::Playing);
    b.events();
    // The deck pauses: the take loops on. It starts again 3000 frames later than where its beats were.
    b.playing = false;
    b.runUntil(10000 + 14 * 22050);
    b.deckZero += 3000;
    b.playing = true;
    // The first bar after it starts again finds the take off, the second agrees and moves it.
    b.runUntil(static_cast<std::uint64_t>(b.deckZero + 19 * 22050));
    CHECK(b.events().empty());
    b.runUntil(static_cast<std::uint64_t>(b.deckZero + 23 * 22050 + 100));
    const auto ev = b.events();
    CHECK(ev.size() == 1 && ev[0].kind == engine::TakeEvent::Kind::Realigned && near(ev[0].value, 3000, 1));
    const auto beat = static_cast<std::size_t>(b.deckZero + 21 * 22050);
    CHECK(near(b.tappedL[beat], 0.5f, 1e-3) && near(b.tappedL[beat + 22050], 0.5f, 1e-3));

    // Started on the next bar from its top, then stopped and undone before the bar: it plays on.
    b.bank.toggleMain(0);
    CHECK(b.bank.info(0).startWait);
    b.runUntil(static_cast<std::uint64_t>(b.deckZero + 24 * 22050 + 600));
    CHECK(b.bank.info(0).onMain && ! b.bank.info(0).startWait);
    const auto bar = static_cast<std::size_t>(b.deckZero + 24 * 22050);
    CHECK(b.mainL[bar - 22050] == 0.0f && near(b.mainL[bar], 1.0f / engine::kLaunchFadeFrames, 1e-4));
    b.runUntil(static_cast<std::uint64_t>(b.deckZero + 28 * 22050 + 600));
    CHECK(near(b.mainL[static_cast<std::size_t>(b.deckZero + 28 * 22050)], 1.0f, 1e-3));
    b.bank.toggleMain(0);
    b.bank.toggleMain(0); // undone before the bar
    b.runUntil(static_cast<std::uint64_t>(b.deckZero + 33 * 22050));
    CHECK(b.bank.info(0).onMain);
    int onAir = 0;
    for (const auto& e : b.events())
        if (e.kind == engine::TakeEvent::Kind::OnAir)
            onAir += e.value == 1 ? 1 : 100;
    CHECK(onAir == 1);

    b.bank.clear(0);
    b.runUntil(b.at + 1024);
    CHECK(b.bank.info(0).state == engine::TakeState::Empty);
}
} // namespace

// A master whose beats fall a little off its announced tempo, as two clocks differ: the takes follow, never moved.
void followsASlowDrift(double ppm)
{
    Bench b;
    b.periodFrames = 64;
    b.masterFpb = Bench::kFpb * 88.0 / 127.0;
    b.masterBeat = b.masterFpb * (1 + ppm * 1e-6);
    b.runUntil(10000 + 3 * 22050);
    b.bank.arm(0, b.take.data(), 44100 * 20, b.at);
    b.runUntil(10000 + 13 * 22050);
    CHECK(b.bank.info(0).state == engine::TakeState::Playing);
    b.events();
    b.runUntil(10000 + 44100 * 120);
    for (const auto& e : b.events())
        CHECK(e.kind != engine::TakeEvent::Kind::Realigned);
}

// A take cut from a deck at its own tempo, out of the master's phase, goes on the master's beats as it finishes,
// not a jump of up to half a bar later.
void finishesOnTheMastersBeats()
{
    Bench b;
    b.periodFrames = 64;
    b.masterFpb = Bench::kFpb * 88.0 / 127.0;
    b.runUntil(10000 + 3 * 22050);
    b.bank.arm(0, b.take.data(), 44100 * 20, b.at);
    b.runUntil(10000 + 40 * 22050);
    CHECK(b.bank.info(0).state == engine::TakeState::Playing);
    for (const auto& e : b.events())
        CHECK(e.kind != engine::TakeEvent::Kind::Realigned);
    // Its clicks, sped up to the master's tempo, fall on the master's beats.
    int clicks = 0;
    double worst = 0;
    for (auto i = static_cast<std::size_t>(10000 + 10 * 22050); i < b.tappedL.size(); ++i)
        if (b.tappedL[i] > 0.3f && b.tappedL[i] >= b.tappedL[i - 1] && b.tappedL[i] >= b.tappedL[i + 1])
        {
            const double k = (static_cast<double>(i) - b.deckZero) / b.masterFpb;
            worst = std::max(worst, std::fabs(k - std::round(k)) * b.masterFpb);
            ++clicks;
        }
    CHECK(clicks >= 10 && worst < 3);
}

// A take heard nowhere for a while only keeps its clock: back on a bar, its clicks fall on the
// master's beats again, with nothing left over from before.
void comesBackInPlace()
{
    Bench b;
    b.periodFrames = 64;
    b.masterFpb = Bench::kFpb * 88.0 / 127.0;
    b.runUntil(10000 + 3 * 22050);
    b.bank.arm(0, b.take.data(), 44100 * 20, b.at);
    b.runUntil(10000 + 20 * 22050);
    CHECK(b.bank.info(0).state == engine::TakeState::Playing);
    b.tap = -1;
    b.runUntil(10000 + 30 * 22050);
    CHECK(loudest(b.tappedL, 10000 + 20.1 * 22050, 10000 + 30 * 22050) == 0.0f);
    b.tap = 0;
    b.runUntil(10000 + 40 * 22050);
    for (const auto& e : b.events())
        CHECK(e.kind != engine::TakeEvent::Kind::Realigned);
    int clicks = 0;
    double worst = 0;
    for (auto i = static_cast<std::size_t>(10000 + 30.1 * 22050); i + 1 < b.tappedL.size(); ++i)
        if (b.tappedL[i] > 0.3f && b.tappedL[i] >= b.tappedL[i - 1] && b.tappedL[i] >= b.tappedL[i + 1])
        {
            const double k = (static_cast<double>(i) - b.deckZero) / b.masterFpb;
            worst = std::max(worst, std::fabs(k - std::round(k)) * b.masterFpb);
            ++clicks;
        }
    CHECK(clicks >= 5 && worst < 3);
}

// A start falls with a small correction still being eased in: it starts on the master's bar all the same, the
// correction's step not kept for the rest of the period.
void launchDropsThePull()
{
    Bench b;
    b.masterFpb = Bench::kFpb * 88.0 / 127.0;
    b.runUntil(10000 + 14 * 22050);
    CHECK(b.bank.info(0).state == engine::TakeState::Playing || b.bank.info(0).state == engine::TakeState::Empty);
    b.bank.arm(0, b.take.data(), 44100 * 20, b.at);
    b.runUntil(10000 + 30 * 22050);
    CHECK(b.bank.info(0).state == engine::TakeState::Playing);
    const auto beatAt = [&](long k)
    { return static_cast<std::uint64_t>(b.deckZero + static_cast<double>(k) * b.masterFpb); };
    const long bar = (static_cast<long>((static_cast<double>(b.at) - b.deckZero) / b.masterFpb) / 4 + 1) * 4;
    b.jitterBeat = bar; // its bar comes late: the take eases toward it, and its start falls on the next bar
    b.jitterFrames = 200;
    b.runUntil(beatAt(bar + 1));
    b.events();
    b.bank.toggleMain(0);
    b.runUntil(beatAt(bar + 9));
    bool onAir = false, checked = false;
    for (engine::TakeEvent e; b.bank.popEvent(e);)
    {
        if (e.kind == engine::TakeEvent::Kind::OnAir && e.value == 1)
            onAir = true;
        else if (onAir && ! checked && e.kind == engine::TakeEvent::Kind::Bar)
        {
            checked = true;
            CHECK(std::fabs(e.value) < 0.05);
        }
    }
    CHECK(onAir && checked);
}

// The master goes away with a start waiting: the take starts at once from its top. A stop waiting
// falls at once too, and a start once the master is back waits for its bar again.
void masterGoesAway(int offset)
{
    Bench b;
    b.masterFpb = Bench::kFpb;
    engine::TakeSettings s;
    s.offsetFrames = offset;
    b.bank.setSettings(s);
    b.runUntil(10000 + 3 * 22050);
    b.bank.arm(0, b.take.data(), 44100 * 20, b.at);
    b.runUntil(10000 + 8.5 * 22050);
    CHECK(b.bank.info(0).state == engine::TakeState::Playing);
    b.bank.toggleMain(0); // waits for the bar at 12
    b.runUntil(10000 + 10.2 * 22050);
    CHECK(b.bank.info(0).startWait && ! b.bank.info(0).onMain);
    b.masterGone = true;
    const auto gone = static_cast<std::size_t>(b.at);
    b.period();
    CHECK(b.bank.info(0).onMain);
    // The take's downbeat, cut `offset` frames late, on the period's first frame
    CHECK(near(b.mainL[gone], 1.0f / engine::kLaunchFadeFrames, 1e-4) && std::fabs(b.mainL[gone + 1]) < 1e-3f);
    // A stop waiting while the master goes falls at once
    b.masterGone = false;
    b.runUntil(10000 + 13.2 * 22050);
    b.events();
    b.bank.toggleMain(0);
    CHECK(b.bank.info(0).stopWait);
    b.masterGone = true;
    b.period();
    CHECK(! b.bank.info(0).onMain && ! b.bank.info(0).stopWait);
    // Back: a start waits for the master's next bar
    b.masterGone = false;
    b.runUntil(10000 + 17.2 * 22050);
    b.bank.toggleMain(0);
    b.runUntil(10000 + 19.9 * 22050);
    CHECK(b.bank.info(0).startWait && ! b.bank.info(0).onMain);
    b.runUntil(10000 + 20.5 * 22050);
    CHECK(b.bank.info(0).onMain);
}

// A pad cut again, cancelled and cut again while the UI reads no events: the frames it hands out are never ones a take
// plays, fades out from or records into, and the engine refuses those all the same.
void replacementOwnsItsFrames(int periodFrames)
{
    Bench b;
    b.periodFrames = periodFrames;
    app::AudioPool pool;
    constexpr std::uint32_t capacity = 44100 * 20;
    constexpr std::size_t floats = 2 * capacity;
    std::uint32_t sent = 0;
    const auto check = [&]
    {
        const auto i = b.bank.info(0);
        engine::TakesSnapshot s;
        s.takes[0] = i;
        s.applied = sent;
        float* f = pool.recording(s, floats, sent++);
        CHECK(f == nullptr || (f != i.buffer && f != i.nextBuffer));
        if (i.buffer != nullptr)
            CHECK(! b.bank.arm(0, const_cast<float*>(i.buffer), capacity, b.at));
        if (i.nextBuffer != nullptr)
            CHECK(! b.bank.arm(0, const_cast<float*>(i.nextBuffer), capacity, b.at));
        return f;
    };
    b.runUntil(10000 + 3 * 22050);
    float* first = check();
    CHECK(first != nullptr && b.bank.arm(0, first, capacity, b.at));
    b.runUntil(10000 + 8.5 * 22050);
    const auto played = b.bank.info(0);
    CHECK(played.state == engine::TakeState::Playing && played.buffer == first);
    // Cut again, cancelled, cut again: the second buffer each time
    float* second = check();
    CHECK(second != nullptr && second != first && b.bank.arm(0, second, capacity, b.at));
    b.period();
    b.bank.cancel(0);
    CHECK(check() == second && b.bank.arm(0, second, capacity, b.at));
    // Whole: it plays from the second buffer while the first fades out, and neither is handed out
    const int made = pool.made();
    while (b.bank.info(0).id == played.id && b.at < 10000 + 30 * 22050)
    {
        b.period();
        check();
    }
    const auto replaced = b.bank.info(0);
    CHECK(replaced.state == engine::TakeState::Playing && replaced.buffer == second && replaced.id != played.id);
    // A period as long as the fade can end it in the same call: the first is busy exactly while it fades out
    CHECK(replaced.nextBuffer == first ? pool.made() == made + 1 : replaced.nextBuffer == nullptr);
    // Faded out: the first is free again, for the next cut
    b.runUntil(b.at + 4096);
    CHECK(b.bank.info(0).nextBuffer == nullptr && check() == first);
}

// A whole take's own copy: held, then freed once nothing holds it and the engine has taken every command that could
// name it and reads it no more. A stale handle finds nothing, and an asset over the budget is refused.
void assets()
{
    app::AudioPool pool;
    std::vector<float> take(2 * 1000, 0.25f);
    const auto a = pool.add(take.data(), 1000);
    CHECK(a.valid() && pool.length(a) == 1000 && pool.frames(a) != take.data() && pool.frames(a)[1999] == 0.25f);
    CHECK(pool.assetBytes() == 2000 * sizeof(float));
    engine::TakesSnapshot s;
    s.takes[3].buffer = pool.frames(a);
    s.applied = 5;
    pool.retain(a);
    pool.release(a, 5);
    pool.collect(s);
    CHECK(pool.frames(a) != nullptr); // still held once
    pool.release(a, 7);
    pool.collect(s);
    CHECK(pool.frames(a) != nullptr); // the engine reads it
    s.takes[3].buffer = nullptr;
    pool.collect(s);
    CHECK(pool.frames(a) != nullptr); // a command that could name it is not taken yet
    s.applied = 7;
    pool.collect(s);
    CHECK(pool.frames(a) == nullptr && pool.assetBytes() == 0);
    const auto b = pool.add(take.data(), 1000);
    CHECK(b.valid() && b.index == a.index && pool.frames(a) == nullptr && pool.frames(b) != nullptr);
    CHECK(! pool.add(take.data(), static_cast<std::uint32_t>(app::kAudioBudgetBytes / 8)).valid());

    // The room kept for stems to come is refused to everything but a live recording
    const std::size_t room = app::kAudioBudgetBytes - 2000 * sizeof(float);
    CHECK(pool.fits(room) && pool.reserveStems(b) && ! pool.reserveStems(b) && ! pool.fits(room));
    CHECK(pool.fits(room - app::AudioPool::stemBytes(1000)));
    CHECK(pool.recording(s, room / sizeof(float), 7) != nullptr && ! pool.fits(0));
    pool.unreserveStems(b);
    pool.unreserveStems(b);
    CHECK(pool.fits(0) && ! pool.reserveStems(b)); // the recording took it
}

// An asset's stems count with it, and go with it
void assetStems()
{
    app::AudioPool pool;
    engine::TakesSnapshot s{};
    s.applied = 7;
    const std::vector<float> take(2000, 0.5f);
    const auto a = pool.add(take.data(), 1000);
    pool.release(a, 7);
    pool.collect(s);
    const auto b = pool.add(take.data(), 1000);
    const auto stems = [] { return std::make_unique<float[]>(engine::kStemChannels * 1000); };
    CHECK(pool.stems(b) == nullptr && ! pool.attachStems(a, stems()) && ! pool.attachStems(b, nullptr));
    CHECK(pool.reserveStems(b));
    CHECK(pool.attachStems(b, stems()) && pool.stems(b) != nullptr && ! pool.attachStems(b, stems()));
    CHECK(pool.assetBytes() == (2 + engine::kStemChannels) * 1000 * sizeof(float));
    CHECK(pool.fits(app::kAudioBudgetBytes - pool.assetBytes()) && ! pool.reserveStems(b));
    pool.release(b, 7);
    pool.collect(s);
    CHECK(pool.stems(b) == nullptr && pool.assetBytes() == 0);
}

// Knobs turned for a take that another one replaced before they arrived: the new take ignores them.
void controlsForAnotherTake()
{
    Bench b;
    std::vector<float> second(b.take.size());
    b.runUntil(10000 + 3 * 22050);
    CHECK(b.bank.arm(0, b.take.data(), 44100 * 20, b.at));
    b.runUntil(10000 + 8.5 * 22050);
    const auto old = b.bank.info(0).id;
    CHECK(old != 0 && b.bank.arm(0, second.data(), 44100 * 20, b.at));
    while (b.bank.info(0).id == old && b.at < 10000 + 30 * 22050)
        b.period();
    const auto now = b.bank.info(0).id;
    CHECK(now != old);
    engine::TakeControls k;
    k.level10 = -60;
    CHECK(! b.bank.setControls(0, k, 0, old));
    CHECK(b.bank.setControls(0, k, 0, now));
    CHECK(b.bank.setControls(0, k)); // for whichever plays
}

// A whole take moved to an exact copy of its audio, and put back: on an empty pad stopped, on a playing one at once
// and in its phase, never on a pad that records
// A snapshot's switch: every pad on the same bar. A pad kept leaves MAIN, a new take launches from its top, a cleared
// pad empties. With the unit's period and round trip as well: the bar is the one the outputs play.
void switches(int periodFrames, int roundTripFrames)
{
    Bench b;
    b.periodFrames = periodFrames;
    engine::TakeSettings settings;
    settings.roundTripFrames = roundTripFrames;
    b.bank.setSettings(settings);
    using S = engine::TakeBank::Switch;
    b.runUntil(10000 + 3 * 22050);
    CHECK(b.bank.arm(0, b.take.data(), 44100 * 20, b.at));
    b.runUntil(10000 + 9 * 22050);
    const std::uint32_t length = b.bank.length(0);
    std::vector<float> asset(b.take.begin(), b.take.begin() + 2 * static_cast<std::ptrdiff_t>(length));
    b.bank.toggleMain(0); // on MAIN from 12
    b.runUntil(10000 + 13.5 * 22050);
    CHECK(b.bank.info(0).onMain);
    S keep;
    keep.controls.level10 = -60;
    b.bank.switchTo(0, keep); // off MAIN, quieter, on 16
    S put;
    put.take = S::Take::Put;
    put.restored.id = 99;
    put.restored.buffer = asset.data();
    put.restored.length = length;
    put.restored.cutBeats = 4;
    put.restored.cutFramesPerBeat = Bench::kFpb;
    put.main = true;
    b.bank.switchTo(1, put);
    S empty;
    b.bank.switchTo(2, empty);    // nothing there: nothing launches later
    CHECK(! b.bank.switching(0)); // staged until the go
    b.bank.switchGo();
    CHECK(b.bank.switching(0) && b.bank.switching(1));
    CHECK(b.bank.info(1).switchBeats > 0 && b.bank.info(1).switchBeats <= 4); // empty until then, and it counts
    b.runUntil(10000 + 15.5 * 22050);
    CHECK(b.bank.info(0).onMain && b.bank.info(1).state == engine::TakeState::Empty);
    b.runUntil(10000 + 16.5 * 22050);
    auto i = b.bank.info(1);
    CHECK(! b.bank.info(0).onMain);
    CHECK(i.state == engine::TakeState::Playing && i.id == 99 && i.onMain && ! b.bank.switching(1));
    CHECK(i.switchBeats < 0);
    CHECK(b.bank.info(2).state == engine::TakeState::Empty);
    // Again, the next bar: pad 2 still empty, pad 1 cleared, pad 0 back on MAIN
    S clear;
    clear.take = S::Take::Clear;
    b.bank.switchTo(1, clear);
    keep.main = true;
    b.bank.switchTo(0, keep);
    b.bank.switchGo();
    b.runUntil(10000 + 20.5 * 22050);
    CHECK(b.bank.info(0).onMain && b.bank.info(1).state != engine::TakeState::Playing);
    // On the next beat, for a go that says so
    keep.main = false;
    b.bank.switchTo(0, keep);
    b.bank.switchGo(1);
    b.runUntil(10000 + 22.5 * 22050);
    CHECK(! b.bank.info(0).onMain);
}

// A take a switch keeps on MAIN: it plays on in its phase, or starts again from its top on the bar when asked to
void switchRestarts()
{
    Bench b;
    using S = engine::TakeBank::Switch;
    b.runUntil(10000 + 3 * 22050);
    engine::TakeSettings settings;
    settings.lengthBeats = 8;
    b.bank.setSettings(settings);
    CHECK(b.bank.arm(0, b.take.data(), 44100 * 20, b.at));
    b.runUntil(10000 + 13 * 22050);
    b.bank.toggleMain(0); // on MAIN from 16, 8 beats long
    b.runUntil(10000 + 17.5 * 22050);
    CHECK(b.bank.info(0).onMain && b.bank.info(0).beats == 8 && b.bank.info(0).launches == 1);
    S keep;
    keep.main = true;
    b.bank.switchTo(0, keep);
    b.bank.switchGo();
    b.runUntil(10000 + 21 * 22050); // past 20: 5 beats in
    CHECK(std::fabs(b.bank.info(0).progress - 5.0f / 8) < 0.02f && b.bank.info(0).launches == 1);
    keep.restart = true;
    b.bank.switchTo(0, keep);
    b.bank.switchGo();
    CHECK(b.bank.info(0).onMain && b.bank.info(0).startWait);
    b.runUntil(10000 + 27.5 * 22050); // from 24 anyway, so once more from 28, half way through it
    b.bank.switchTo(0, keep);
    b.bank.switchGo();
    b.runUntil(10000 + 29 * 22050);
    CHECK(std::fabs(b.bank.info(0).progress - 1.0f / 8) < 0.02f && b.bank.info(0).launches == 3);
    CHECK(b.bank.info(0).onMain && ! b.bank.info(0).startWait);
}

// CUE ends on the launch boundary, the bar here, unless it is kept before it. What MAIN's sequence is made of: the
// rounds on MAIN, their least common length, and a count that moves with what changes them.
void cueEnds()
{
    Bench b;
    const auto at = [](double beat) { return static_cast<std::uint64_t>(10000 + beat * 22050); };
    b.runUntil(at(3));
    b.bank.arm(0, b.take.data(), 44100 * 20, b.at); // cut from 4 to 8
    b.runUntil(at(9));
    engine::TakeSettings eight;
    eight.lengthBeats = 8;
    b.bank.setSettings(eight);
    std::vector<float> second(2 * 44100 * 20);
    b.bank.arm(1, second.data(), 44100 * 20, b.at); // from 12 to 20
    b.runUntil(at(21));
    const auto before = b.bank.mainChanges();
    CHECK(b.bank.mainQuarters() == 0 && before == 0); // nothing plays by itself
    b.bank.toggleMain(0);
    b.runUntil(at(25));
    CHECK(b.bank.mainQuarters() == 16 && b.bank.mainChanges() == 1);
    b.bank.toggleMain(1);
    b.runUntil(at(29));
    CHECK(b.bank.mainQuarters() == 32 && b.bank.mainChanges() == 2);
    engine::TakeControls k;
    k.lengthQuarters = 12; // 3 beats against 8: 24
    b.bank.setControls(0, k);
    b.period();
    CHECK(b.bank.mainQuarters() == 96 && b.bank.mainChanges() == 3);

    CHECK(! b.bank.leavingCue() && b.bank.framesToCueEnd(b.at) > 1000000);
    b.runUntil(at(30));
    b.bank.leaveCue();
    CHECK(b.bank.leavingCue() && near(b.bank.beatsToCueEnd(), 2, 0.05));
    CHECK(b.bank.framesToCueEnd(b.at) == static_cast<std::int64_t>(at(32) - b.at));
    b.bank.keepCue();
    CHECK(! b.bank.leavingCue());
}

// A switch cancelled before its bar: the pads play on as they were, and nothing of it comes later. After its bar there
// is nothing to cancel.
void switchCancelled()
{
    Bench b;
    using S = engine::TakeBank::Switch;
    const auto at = [](double beat) { return 10000 + beat * 22050; };
    b.runUntil(at(3));
    CHECK(b.bank.arm(0, b.take.data(), 44100 * 20, b.at));
    b.runUntil(at(9));
    const std::uint32_t length = b.bank.length(0);
    std::vector<float> asset(b.take.begin(), b.take.begin() + 2 * static_cast<std::ptrdiff_t>(length));
    b.bank.toggleMain(0); // on MAIN from 12
    b.runUntil(at(13.5));
    const auto was = b.bank.info(0);
    S off;
    off.controls.level10 = -60;
    S put;
    put.take = S::Take::Put;
    put.restored = {99, asset.data(), length, 4, Bench::kFpb, {}, 0, false};
    put.main = true;
    b.bank.switchTo(0, off);
    b.bank.switchTo(1, put);
    b.bank.switchGo();
    CHECK(b.bank.info(0).stopWait);
    CHECK(b.bank.switchCancel());
    CHECK(! b.bank.switching(0) && ! b.bank.switching(1) && ! b.bank.info(0).stopWait);
    b.runUntil(at(17));
    CHECK(b.bank.info(0).onMain && b.bank.info(0).id == was.id && b.bank.info(0).launches == was.launches);
    CHECK(b.bank.info(1).state == engine::TakeState::Empty);
    // Starting it over is cancelled too, and a STOP pressed meanwhile still stops it
    S again;
    again.main = again.restart = true;
    b.bank.switchTo(0, again);
    b.bank.switchGo();
    CHECK(b.bank.switchCancel() && ! b.bank.info(0).startWait);
    b.bank.switchTo(0, again);
    b.bank.switchGo();
    b.bank.stop();
    CHECK(b.bank.switchCancel());
    b.runUntil(at(20.5));
    CHECK(! b.bank.info(0).onMain && b.bank.info(0).launches == was.launches);
    b.bank.switchTo(1, put);
    b.bank.switchGo();
    b.runUntil(at(24.5));
    CHECK(! b.bank.switchCancel() && b.bank.info(1).id == 99 && b.bank.info(1).onMain);
    // Another in its place just before the bar, for the same bar. A take put where it is already stays and starts over
    S clear;
    clear.take = S::Take::Clear;
    b.bank.switchTo(1, clear);
    b.bank.switchGo();
    b.runUntil(at(27.9));
    CHECK(b.bank.info(1).stopWait || b.bank.switching(1));
    CHECK(b.bank.switchCancel());
    put.restored.controls.level10 = -60;
    put.restart = true;
    b.bank.switchTo(1, put);
    b.bank.switchGo();
    b.runUntil(at(28.5));
    CHECK(! b.bank.switching(1) && b.bank.info(1).id == 99 && b.bank.info(1).onMain && b.bank.info(1).launches == 2);
    CHECK(std::fabs(b.bank.info(1).progress - 0.5f / 4) < 0.02f);
}

// STOP while a snapshot waits: it still switches in on its bar, with nothing launched on MAIN
void switchStopped()
{
    Bench b;
    using S = engine::TakeBank::Switch;
    b.runUntil(10000 + 3 * 22050);
    CHECK(b.bank.arm(0, b.take.data(), 44100 * 20, b.at));
    b.runUntil(10000 + 9 * 22050);
    const std::uint32_t length = b.bank.length(0);
    std::vector<float> asset(b.take.begin(), b.take.begin() + 2 * static_cast<std::ptrdiff_t>(length));
    b.bank.toggleMain(0);
    b.runUntil(10000 + 13.5 * 22050);
    S keep;
    keep.main = true;
    b.bank.switchTo(0, keep);
    S put;
    put.take = S::Take::Put;
    put.restored = {99, asset.data(), length, 4, Bench::kFpb, {}, 0, false};
    put.main = true;
    b.bank.switchTo(1, put);
    b.bank.switchGo();
    b.bank.stop();
    b.bank.stop(); // at once
    b.runUntil(10000 + 16.5 * 22050);
    const auto i = b.bank.info(1);
    CHECK(i.state == engine::TakeState::Playing && i.id == 99 && ! i.onMain);
    CHECK(! b.bank.info(0).onMain);
}

// A take of two bars read from the track, put in at the end of the one bar it replaces on MAIN
void restoresFromTop()
{
    Bench b;
    b.runUntil(10000 + 3 * 22050);
    CHECK(b.bank.arm(0, b.take.data(), 44100 * 20, b.at));
    b.runUntil(10000 + 9 * 22050);
    b.bank.toggleMain(0); // on MAIN from 12
    b.runUntil(static_cast<std::uint64_t>(10000 + 15.95 * 22050));
    std::vector<float> two(static_cast<std::size_t>(2 * 8 * 22050));
    for (std::size_t i = 0; i < two.size(); ++i)
        two[i] = 0.1f * static_cast<float>(i / (2 * 22050) + 1); // its beat, from 1
    engine::TakeBank::Restored r;
    r.id = 99;
    r.buffer = two.data();
    r.length = 8 * 22050;
    r.cutBeats = 8;
    r.cutFramesPerBeat = Bench::kFpb;
    r.fromTop = true;
    CHECK(b.bank.restore(0, r));
    CHECK(b.bank.info(0).onMain);
    b.runUntil(10000 + 25 * 22050);
    for (int k = 0; k < 9; ++k)
        CHECK(near(b.mainL[static_cast<std::size_t>(10000 + (16.5 + k) * 22050)], 0.1f * static_cast<float>(k % 8 + 1),
                   1e-3));
}

// Undone while it plays, a take goes on where it would be had it never been replaced, whatever bar the new one came in
// on
void restoresWhereItWas()
{
    Bench b;
    const auto until = [&](double beat) { b.runUntil(static_cast<std::uint64_t>(10000 + beat * 22050)); };
    std::vector<float> two(static_cast<std::size_t>(2 * 8 * 22050));
    for (std::size_t i = 0; i < two.size(); ++i)
        two[i] = 0.1f * static_cast<float>(i / (2 * 22050) + 1); // its beat, from 1
    engine::TakeBank::Restored first;
    first.id = 90;
    first.buffer = two.data();
    first.length = 8 * 22050;
    first.cutBeats = 8;
    first.cutFramesPerBeat = Bench::kFpb;
    const auto playsOn = [&](int from, int to)
    {
        until(to + 1);
        for (int k = from; k < to; ++k)
            CHECK(near(b.mainL[static_cast<std::size_t>(10000 + (k + 0.5) * 22050)],
                       0.1f * static_cast<float>((k - 4) % 8 + 1), 1e-3));
    };
    until(1.5);
    first.stopped = true;
    CHECK(b.bank.restore(0, first));
    first.stopped = false;
    until(3);
    b.bank.toggleMain(0); // on MAIN from 4
    playsOn(4, 6);
    std::vector<std::vector<float>> bars;
    std::vector<engine::TakeBank::Restored> recorded;
    const auto record = [&](double end) // the bar before `end` in its place
    {
        CHECK(b.bank.arm(0, b.take.data(), 44100 * 20, b.at));
        until(end + 0.5);
        const auto info = b.bank.info(0);
        CHECK(info.state == engine::TakeState::Playing && b.bank.length(0) == 4 * 22050);
        bars.emplace_back(b.take.begin(), b.take.begin() + 2 * 4 * 22050);
        auto r = first;
        r.id = info.id;
        r.buffer = bars.back().data();
        r.length = 4 * 22050;
        r.cutBeats = 4;
        CHECK(b.bank.rebind(0, info.id, r.buffer));
        recorded.push_back(r);
    };
    bars.reserve(2);
    record(12);
    CHECK(b.bank.restore(0, first)); // undone
    playsOn(13, 14);
    CHECK(b.bank.restore(0, recorded[0])); // redone
    until(17);
    record(24);
    CHECK(b.bank.restore(0, recorded[0])); // undone twice
    until(25.2);
    CHECK(b.bank.restore(0, first));
    playsOn(26, 36);
    CHECK(b.bank.restore(0, recorded[1])); // and past a redo
    until(38.2);
    CHECK(b.bank.restore(0, first));
    playsOn(39, 44);
}

// As many replacements as are remembered, undone one by one: the first take still goes on where it would be
void undoesThemAll()
{
    Bench b;
    std::vector<float> two(static_cast<std::size_t>(2 * 8 * 22050));
    for (std::size_t i = 0; i < two.size(); ++i)
        two[i] = 0.1f * static_cast<float>(i / (2 * 22050) + 1); // its beat, from 1
    engine::TakeBank::Restored r;
    r.buffer = two.data();
    r.cutFramesPerBeat = Bench::kFpb;
    double beat = 1.5;
    const auto put = [&](std::uint32_t id)
    {
        r.id = id;
        r.cutBeats = id == 90 ? 8 : 4;
        r.length = static_cast<std::uint32_t>(r.cutBeats) * 22050;
        CHECK(b.bank.restore(0, r));
        beat += 1;
        b.runUntil(static_cast<std::uint64_t>(10000 + beat * 22050));
    };
    b.runUntil(static_cast<std::uint64_t>(10000 + beat * 22050));
    r.stopped = true;
    put(90);
    r.stopped = false;
    b.bank.toggleMain(0); // on MAIN from 4
    b.runUntil(static_cast<std::uint64_t>(10000 + 5.2 * 22050));
    CHECK(b.bank.arm(0, b.take.data(), 44100 * 20, b.at)); // from 8 to 12: a bar off the first take's own two
    beat = 13.2;
    b.runUntil(static_cast<std::uint64_t>(10000 + beat * 22050));
    const auto recorded = b.bank.info(0).id;
    CHECK(recorded > 90 && recorded < 101);
    for (std::uint32_t id = 102; id <= 116; ++id)
        put(id);
    for (std::uint32_t id = 115; id > 101; --id)
        put(id);
    put(recorded);
    put(90);
    const int from = static_cast<int>(beat) + 1;
    b.runUntil(static_cast<std::uint64_t>(10000 + (from + 9) * 22050.0));
    for (int k = from; k < from + 8; ++k)
        CHECK(near(b.mainL[static_cast<std::size_t>(10000 + (k + 0.5) * 22050)],
                   0.1f * static_cast<float>((k - 4) % 8 + 1), 1e-3));
}

// Counted at double when it was replaced, a take comes back at double, though the master's tempo asks for another by
// now
void undoKeepsTheCount()
{
    Bench b;
    engine::TakeSettings s;
    s.halfDouble = true;
    b.bank.setSettings(s);
    b.masterFpb = Bench::kFpb * 120.0 / 230.0;
    b.runUntil(10000 + 5 * 22050 + 300);
    CHECK(b.bank.arm(0, b.take.data(), 44100 * 20, b.at));
    b.runUntil(10000 + 13 * 22050);
    const auto was = b.bank.info(0);
    CHECK(was.tempoScale == 2.0f && was.beats == 8);
    std::vector<float> kept(b.take.begin(), b.take.begin() + 2 * 4 * 22050);
    b.deckZero += std::floor((static_cast<double>(b.at) - b.deckZero) / (4 * b.masterFpb) + 1) * 4 * b.masterFpb;
    b.masterFpb = Bench::kFpb * 120.0 / 160.0;
    b.runUntil(static_cast<std::uint64_t>(b.deckZero + 6 * b.masterFpb));
    engine::TakeBank::Restored r;
    r.id = was.id + 50;
    r.buffer = kept.data();
    r.length = 4 * 22050;
    r.cutBeats = 4;
    r.cutFramesPerBeat = Bench::kFpb;
    CHECK(b.bank.restore(0, r) && b.bank.info(0).tempoScale == 1.0f);
    b.period();
    r.id = was.id;
    CHECK(b.bank.restore(0, r));
    CHECK(b.bank.info(0).tempoScale == 2.0f && b.bank.info(0).beats == 8);
    r.id = was.id + 50; // the redo as well
    CHECK(b.bank.restore(0, r) && b.bank.info(0).tempoScale == 1.0f);
}

// REC tells the bank once it is let go. The downbeat that came meanwhile is the one meant, a beat later too, but not
// when the deck jumped on the way
void recLetGoPastTheDownbeat()
{
    for (const bool jumps : {false, true})
    {
        Bench b;
        b.fpb = 60.0 / 150.0 * 44100;
        const double bar = b.deckZero + 8 * b.fpb;
        const auto pressed = static_cast<std::uint64_t>(bar - 0.030 * 44100);
        b.runUntil(static_cast<std::uint64_t>(bar + 0.5 * b.fpb));
        if (jumps)
            b.deckZero += b.fpb;
        b.runUntil(pressed + static_cast<std::uint64_t>(0.450 * 44100));
        CHECK(b.bank.arm(0, b.take.data(), 44100 * 20, pressed));
        b.runUntil(static_cast<std::uint64_t>(bar + 4.5 * b.fpb));
        CHECK((b.bank.info(0).state == engine::TakeState::Playing) == ! jumps);
        if (! jumps)
            CHECK(b.bank.length(0) == 4 * 17640 && near(b.take[0], 1.0f, 1e-3));
    }
}

void restores()
{
    Bench b;
    const auto at = [](double beat) { return static_cast<std::size_t>(10000 + beat * 22050); };
    b.runUntil(10000 + 3 * 22050);
    CHECK(b.bank.arm(0, b.take.data(), 44100 * 20, b.at));
    b.runUntil(10000 + 9 * 22050);
    const auto whole = b.bank.info(0);
    CHECK(whole.state == engine::TakeState::Playing && whole.id != 0 && b.bank.length(0) == 4 * 22050);
    const std::uint32_t length = b.bank.length(0);
    std::vector<float> asset(b.take.begin(), b.take.begin() + 2 * static_cast<std::ptrdiff_t>(length));
    CHECK(! b.bank.rebind(0, whole.id + 1, asset.data()));
    CHECK(b.bank.rebind(0, whole.id, asset.data()) && b.bank.frames(0) == asset.data());
    b.bank.toggleMain(0); // on MAIN from 12
    b.runUntil(10000 + 13.5 * 22050);
    CHECK(near(b.mainL[at(13)], 0.5f, 1e-3)); // after its fade in from silence
    // Undone to a quieter take: at once, in the bar's phase, on MAIN as it was
    std::vector<float> quiet(asset);
    for (auto& s : quiet)
        s *= 0.5f;
    engine::TakeBank::Restored r;
    r.id = 99;
    r.buffer = quiet.data();
    r.length = length;
    r.cutBeats = 4;
    r.cutFramesPerBeat = Bench::kFpb;
    CHECK(b.bank.restore(0, r));
    auto i = b.bank.info(0);
    CHECK(i.id == 99 && i.onMain && i.nextBuffer == asset.data());
    // The loud one put back on an empty pad: stopped, then launched on the next bar
    r.id = whole.id;
    r.buffer = asset.data();
    CHECK(b.bank.restore(1, r));
    i = b.bank.info(1);
    CHECK(i.state == engine::TakeState::Playing && ! i.onMain && i.id == whole.id);
    b.bank.toggleMain(1);
    b.runUntil(10000 + 20.5 * 22050);
    CHECK(b.bank.info(0).nextBuffer == nullptr);
    CHECK(near(b.mainL[at(14)], 0.25f, 1e-3) && near(b.mainL[at(16)], 0.5f, 0.1));
    CHECK(near(b.mainL[at(17)], 0.75f, 1e-3) && near(b.mainL[at(20)], 1.5f, 1e-3));
    // Never on a pad that records
    CHECK(b.bank.arm(2, b.take.data() + 2 * 44100 * 10, 44100 * 10, b.at));
    CHECK(! b.bank.restore(2, r));
    // Never with a beat its audio does not have
    r.cutFramesPerBeat = 1e-9;
    CHECK(! b.bank.restore(3, r));
    r.cutFramesPerBeat = Bench::kFpb;
    // A loaded session's on a playing pad: stopped, off MAIN, the playing one fading out
    r.id = 100;
    r.stopped = true;
    CHECK(b.bank.restore(1, r));
    i = b.bank.info(1);
    CHECK(i.state == engine::TakeState::Playing && ! i.onMain && i.nextBuffer == asset.data());
}

// STOP stops a pad, and a loaded session's take comes in on it: PLAY does not launch the new one
void restoreForgetsStop()
{
    Bench b;
    b.runUntil(10000 + 3 * 22050);
    CHECK(b.bank.arm(0, b.take.data(), 44100 * 20, b.at));
    b.runUntil(10000 + 9 * 22050);
    b.bank.toggleMain(0);
    b.runUntil(10000 + 14 * 22050);
    CHECK(b.bank.info(0).onMain);
    b.bank.stop();
    b.runUntil(10000 + 17 * 22050);
    const std::uint32_t length = b.bank.length(0);
    std::vector<float> asset(b.take.begin(), b.take.begin() + 2 * static_cast<std::ptrdiff_t>(length));
    engine::TakeBank::Restored r;
    r.id = 50;
    r.buffer = asset.data();
    r.length = length;
    r.cutBeats = 4;
    r.cutFramesPerBeat = Bench::kFpb;
    r.stopped = true;
    CHECK(b.bank.restore(0, r));
    b.bank.play();
    b.runUntil(10000 + 26 * 22050);
    CHECK(! b.bank.info(0).onMain);
}

// A take through an effect that changes nothing plays as one without, through its launches and stops. An echo rings on
// where the take was once it stops, and MAIN's does not start before the bar.
void throughItsEffects()
{
    std::vector<float> memory(engine::TakeBank::kEffectFloats, 100.0f);
    static Bench plain, flat, echo;
    engine::TakeControls eq, delay;
    eq.fx[1] = engine::freshFx(engine::FxType::Eq);
    delay.fx[0] = engine::freshFx(engine::FxType::Echo);
    delay.fx[0].value = {3, 60, 0, 0, 50}; // half a beat, 60 %, all of both
    std::vector<float> more(engine::TakeBank::kEffectFloats, 100.0f);
    flat.bank.attachEffects(memory.data());
    echo.bank.attachEffects(more.data());
    const auto beat = [](int k) { return static_cast<std::uint64_t>(10000 + k * 22050); };
    for (Bench* b : {&plain, &flat, &echo})
    {
        CHECK(b->bank.arm(0, b->take.data(), static_cast<std::uint32_t>(b->take.size() / 2), 0));
        b->runUntil(beat(16));
        CHECK(b->bank.setControls(0, b == &flat ? eq : b == &echo ? delay : engine::TakeControls{}));
        b->tap = b == &echo ? -1 : 0;
        b->runUntil(beat(18));
        b->bank.toggleMain(0); // on the bar at 20
        b->runUntil(beat(26));
        b->runUntil(beat(30));
        b->bank.toggleMain(0); // on the bar at 32
        b->runUntil(beat(44));
    }
    float main = 0, tapped = 0;
    for (std::size_t i = beat(16) + 4096; i < plain.mainL.size(); ++i)
    {
        main = std::max(main, std::fabs(plain.mainL[i] - flat.mainL[i]));
        tapped = std::max(tapped, std::fabs(plain.tappedL[i] - flat.tappedL[i]));
    }
    CHECK(main < 1e-3f && tapped < 1e-3f);
    const auto peak = [&](const std::vector<float>& x, std::uint64_t from, std::uint64_t to)
    {
        float p = 0;
        for (auto i = from; i < to; ++i)
            p = std::max(p, std::fabs(x[static_cast<std::size_t>(i)]));
        return p;
    };
    CHECK(peak(plain.mainL, beat(21), beat(22)) > 0.3f);
    CHECK(peak(echo.mainL, beat(18), beat(20) - 100) == 0.0f);
    CHECK(peak(plain.mainL, beat(32) + 100, beat(44)) == 0.0f);
    CHECK(peak(echo.mainL, beat(32) + 100, beat(33)) > 0.05f);
    CHECK(peak(echo.mainL, beat(42), beat(44)) < 0.01f);
    // The same while INPUT listens to it, which hears it go on without a gap
    std::vector<float> last(engine::TakeBank::kEffectFloats, 100.0f);
    static Bench heard;
    heard.bank.attachEffects(last.data());
    CHECK(heard.bank.arm(0, heard.take.data(), static_cast<std::uint32_t>(heard.take.size() / 2), 0));
    heard.runUntil(beat(16));
    CHECK(heard.bank.setControls(0, delay));
    heard.bank.toggleMain(0);
    heard.runUntil(beat(30));
    heard.bank.toggleMain(0);
    heard.runUntil(beat(46));
    CHECK(peak(heard.mainL, beat(32) + 100, beat(33)) > 0.05f);
    CHECK(peak(heard.mainL, beat(42), beat(44)) < 0.01f);
    float apart = 0; // its rounds, before and after
    for (auto i = static_cast<std::size_t>(beat(28)); i < beat(32); ++i)
        apart = std::max(apart, std::fabs(heard.tappedL[i] - heard.tappedL[i + 4 * 22050]));
    CHECK(apart <
          0.15f); // the two fade into each other, and the echo's limiter holds back less of a click in two parts
}

// What rings belongs to the sound that made it: it never brings that sound where it is not heard, and is not cut short
// by the next one
void ringsOutWithItsSound()
{
    const auto beat = [](double k) { return static_cast<std::uint64_t>(10000 + k * 22050); };
    const auto peak = [](const std::vector<float>& x, std::uint64_t from, std::uint64_t to)
    {
        float p = 0;
        for (auto i = from; i < to; ++i)
            p = std::max(p, std::fabs(x[static_cast<std::size_t>(i)]));
        return p;
    };
    // Eight beats of a tone, quiet in the first two
    std::vector<float> steps(2 * 8 * 22050), silence(2 * 8 * 22050);
    for (std::size_t i = 0; i < steps.size(); ++i)
        steps[i] = (i < 2 * 2 * 22050 ? 0.2f : 0.6f) * std::sin(static_cast<float>(i / 2 % 441) * 6.2831853f / 147.0f);
    engine::TakeBank::Restored r;
    r.id = 50;
    r.buffer = steps.data();
    r.length = 8 * 22050;
    r.cutBeats = 8;
    r.cutFramesPerBeat = Bench::kFpb;
    r.stopped = true;
    r.controls.fx[0] = engine::freshFx(engine::FxType::Echo);
    r.controls.fx[0].value = {3, 40, 0, 0, 50}; // half a beat, 40 %, all of both
    std::vector<std::vector<float>> memory(3, std::vector<float>(engine::TakeBank::kEffectFloats, 100.0f));

    // Stopped on MAIN while INPUT records it: it is over there after its echoes, and INPUT hears it go on
    static Bench tapped;
    tapped.bank.attachEffects(memory[0].data());
    tapped.runUntil(beat(8));
    CHECK(tapped.bank.restore(0, r));
    tapped.tap = 0;
    tapped.bank.toggleMain(0); // on the bar at 12
    tapped.runUntil(beat(26));
    tapped.bank.toggleMain(0); // on the bar at 28
    tapped.runUntil(beat(46));
    CHECK(peak(tapped.mainL, beat(26), beat(28)) > 0.5f);
    CHECK(peak(tapped.mainL, beat(28) + 1000, beat(28.5)) > 0.05f);
    CHECK(peak(tapped.mainL, beat(38), beat(46)) < 0.01f);
    float apart = 0;
    for (auto i = static_cast<std::size_t>(beat(28)); i < beat(36); ++i)
        apart = std::max(apart, std::fabs(tapped.tappedL[i] - tapped.tappedL[i + 8 * 22050]));
    CHECK(apart < 0.12f); // the limiter, as above

    // Launched from its top while INPUT hears it elsewhere: MAIN hears its top alone, INPUT its echoes too
    static Bench heard;
    heard.bank.attachEffects(memory[1].data());
    heard.runUntil(beat(8));
    CHECK(heard.bank.restore(0, r));
    heard.runUntil(beat(18));
    if (peak(heard.tappedL, beat(16.1), beat(17)) > 0.5f) // the bar at 20 would be its top for INPUT too
        heard.runUntil(beat(22));
    const double launch = std::ceil((static_cast<double>(heard.at) - 10000) / 22050 / 4) * 4;
    heard.bank.toggleMain(0);
    heard.runUntil(beat(launch + 4));
    CHECK(peak(heard.tappedL, beat(launch - 1), beat(launch)) > 0.5f);
    CHECK(peak(heard.mainL, beat(launch - 1), beat(launch) - 4) == 0.0f);
    CHECK(peak(heard.mainL, beat(launch), beat(launch + 0.4)) > 0.15f);
    CHECK(peak(heard.mainL, beat(launch) + 40, beat(launch + 0.4)) < 0.21f);
    CHECK(peak(heard.mainL, beat(launch) + 300, beat(launch + 1.9)) < 0.52f);
    CHECK(peak(heard.tappedL, beat(launch) + 1000, beat(launch + 0.4)) > 0.4f);

    // Another take in its place, without an echo: the one before rings on
    static Bench replaced;
    replaced.bank.attachEffects(memory[2].data());
    replaced.runUntil(beat(8));
    CHECK(replaced.bank.restore(0, r));
    replaced.bank.toggleMain(0);
    replaced.runUntil(beat(23));
    auto next = r;
    next.id = 51;
    next.buffer = silence.data();
    next.stopped = false;
    next.controls = {};
    CHECK(replaced.bank.restore(0, next));
    replaced.runUntil(beat(36));
    CHECK(peak(replaced.mainL, beat(22), beat(23)) > 0.5f);
    CHECK(peak(replaced.mainL, beat(23) + 1000, beat(23.5)) > 0.15f);
    CHECK(peak(replaced.mainL, beat(33), beat(36)) < 0.01f);
}

// A split take plays its own audio, bit for bit, until a stem goes off. Then the stems left, gliding both ways, and
// PITCH and a jump read them too.
void stems()
{
    const auto cut = [](Bench& b)
    {
        b.runUntil(10000 + 3 * 22050);
        CHECK(b.bank.arm(0, b.take.data(), 44100 * 20, b.at));
        b.runUntil(10000 + 9 * 22050);
        b.bank.toggleMain(0); // on MAIN from 12
        b.runUntil(10000 + 13 * 22050);
    };
    Bench whole, split;
    cut(whole);
    cut(split);
    const std::uint32_t length = split.bank.length(0), id = split.bank.info(0).id;
    const float part[engine::kStems] = {0.125f, 0.25f, 0.0625f, 0.03125f}; // the right channel's negative
    std::vector<float> stems(static_cast<std::size_t>(engine::kStemChannels) * length);
    for (std::size_t i = 0; i < stems.size(); ++i)
        stems[i] = (i % 2 == 0 ? 1.0f : -1.0f) * part[i % engine::kStemChannels / 2];
    const auto last = [](const Bench& b) { return b.mainL[static_cast<std::size_t>(b.at) - 1]; };
    const auto run = [&](double beats)
    {
        whole.runUntil(static_cast<double>(whole.at) + beats * 22050);
        split.runUntil(static_cast<double>(split.at) + beats * 22050);
    };
    const auto set = [&](engine::StemMask on, int cents = 0)
    {
        engine::TakeControls c;
        c.stems = on;
        c.cents = cents;
        split.bank.setControls(0, c);
    };
    set(engine::stemBit(engine::Stem::Bass)); // not split yet: the take whole
    run(0.5);
    CHECK(whole.mainL == split.mainL);
    set(engine::kAllStems);
    CHECK(split.bank.rebind(0, id, split.take.data(), stems.data()));
    run(4);
    CHECK(whole.mainL == split.mainL && whole.tappedL == split.tappedL);

    set(engine::stemBit(engine::Stem::Drums) | engine::stemBit(engine::Stem::Bass));
    run(0.1);
    CHECK(near(last(split), 0.375f, 1e-5));
    set(engine::stemBit(engine::Stem::Bass));
    const auto from = static_cast<std::size_t>(split.at);
    run(0.1);
    CHECK(near(last(split), 0.25f, 1e-5));
    float most = 0; // no step larger than the glide's
    for (std::size_t i = from; i < split.mainL.size(); ++i)
        most = std::max(most, std::fabs(split.mainL[i] - split.mainL[i - 1]));
    CHECK(most > 0 && most < 1.1f * 0.125f / engine::StemMix::kGlideFrames);
    set(engine::stemBit(engine::Stem::Bass), 700); // its grains read the stem
    run(0.5);
    CHECK(near(last(split), 0.25f, 1e-3));
    set(0);
    run(0.1);
    CHECK(last(split) == 0);
    // Each at its level, glided to as well. The gains it gives are what is heard
    engine::TakeControls levels;
    levels.stemLevels = {0, -60, engine::kLevelOff, 100};
    split.bank.setControls(0, levels);
    run(0.1);
    CHECK(near(last(split), 0.125f + 0.25f * engine::levelGain(-60) + 0.03125f, 1e-5));
    CHECK((split.bank.info(0).stemGains == std::array<float, 4>{1, engine::levelGain(-60), 0, 1}));
    levels.stems = engine::stemBit(engine::Stem::Bass);
    split.bank.setControls(0, levels);
    run(0.1);
    CHECK(near(last(split), 0.25f * engine::levelGain(-60), 1e-5));
    set(engine::kAllStems);
    run(1);
    CHECK((split.bank.info(0).stemGains == std::array<float, 4>{1, 1, 1, 1}));
    const auto settled = static_cast<std::ptrdiff_t>(split.mainL.size());
    run(4);
    CHECK(std::equal(whole.mainL.begin() + settled, whole.mainL.end(), split.mainL.begin() + settled));

    // Put back with a stem alone: that stem from the start
    engine::TakeBank::Restored r;
    r.id = id;
    r.buffer = split.take.data();
    r.stems = stems.data();
    r.length = length;
    r.cutBeats = 4;
    r.cutFramesPerBeat = Bench::kFpb;
    r.controls.stems = engine::stemBit(engine::Stem::Vocals);
    CHECK(split.bank.restore(0, r));
    run(0.5);
    CHECK(near(last(split), 0.0625f, 1e-5));
}

// A stem that changes takes on a bar: the old one is out by the bar, and the take that launches is heard with its own
// stem alone from there, INPUT listening to it before or not
void stemHandover(bool tapped, int periodFrames)
{
    Bench b;
    b.periodFrames = periodFrames;
    b.runUntil(10000 + 3 * 22050);
    CHECK(b.bank.arm(0, b.take.data(), 44100 * 20, b.at));
    b.runUntil(10000 + 9 * 22050);
    const std::uint32_t length = b.bank.length(0);
    std::vector<float> asset(b.take.begin(), b.take.begin() + 2 * static_cast<std::ptrdiff_t>(length));
    const auto split = [&](float drums, float others)
    {
        std::vector<float> out(static_cast<std::size_t>(engine::kStemChannels) * length);
        for (std::size_t i = 0; i < out.size(); ++i)
            out[i] = i % engine::kStemChannels < 2 ? drums : others;
        return out;
    };
    const std::vector<float> first = split(0.125f, 0.0f), second = split(0.25f, 0.5f);
    const auto put = [&](int slot, const std::vector<float>& stems, engine::StemMask on)
    {
        engine::TakeBank::Restored r;
        r.id = static_cast<std::uint32_t>(90 + slot);
        r.buffer = asset.data();
        r.stems = stems.data();
        r.length = length;
        r.cutBeats = 4;
        r.cutFramesPerBeat = Bench::kFpb;
        r.controls.stems = on;
        r.stopped = true;
        CHECK(b.bank.restore(slot, r));
    };
    const auto drums = engine::stemBit(engine::Stem::Drums), bass = engine::stemBit(engine::Stem::Bass);
    put(0, first, drums | bass);
    put(1, second, engine::kAllStems);
    b.bank.toggleMain(0); // on MAIN from 12
    b.tap = tapped ? 1 : -1;
    b.runUntil(10000 + 13.5 * 22050);
    engine::TakeBank::Switch leaves, comes;
    leaves.main = comes.main = true;
    leaves.controls.stems = bass;
    comes.controls.stems = drums;
    b.bank.switchTo(0, leaves);
    b.bank.switchTo(1, comes);
    b.bank.switchGo();
    b.runUntil(10000 + 16.5 * 22050);
    const auto bar = static_cast<std::size_t>(10000 + 16 * 22050);
    CHECK(near(b.mainL[bar - 300], 0.125f, 1e-5));
    CHECK(std::fabs(b.mainL[bar - 1]) < 0.002f && std::fabs(b.mainL[bar]) < 0.02f);
    float most = 0;
    for (std::size_t i = bar; i < bar + 1000; ++i)
        most = std::max(most, std::fabs(b.mainL[i]));
    CHECK(near(most, 0.25f, 1e-4) && near(b.mainL[bar + engine::kLaunchFadeFrames], 0.25f, 1e-4));
}

int main()
{
    stems();
    for (const bool tapped : {false, true})
        for (const int frames : {64, 256, 441})
            stemHandover(tapped, frames);
    restores();
    restoresFromTop();
    switches(256, 0);
    switches(64, 192);
    switchStopped();
    switchCancelled();
    switchRestarts();
    cueEnds();
    restoreForgetsStop();
    restoresWhereItWas();
    undoesThemAll();
    undoKeepsTheCount();
    recLetGoPastTheDownbeat();
    assets();
    assetStems();
    transportCorners();
    copyBudget();
    sharedBudget();
    eventsAfterTheSnapshot();
    ring();
    grid();
    armAndLoop();
    knobs();
    followsTheTempo();
    followsFarTempos();
    slicesFollowTheTempo();
    groovesKeepTheBars();
    varies();
    variesAsItsPad();
    shortRoundsFollowTheTempo();
    halfDouble();
    cancel();
    waitsForTheDeck();
    offsetAndGrace();
    retro();
    overASpareTake();
    loopFromTheDeck();
    followsTheBar();
    finishesOnTheMastersBeats();
    comesBackInPlace();
    launchDropsThePull();
    for (const double ppm : {200.0, -200.0, 1000.0, -1000.0})
        followsASlowDrift(ppm);
    movesOnlyOnBarsInARow();
    transport();
    pauses();
    rerecord();
    playWaitsForTheNextBar();
    playsOnTheMastersBars();
    playsOnFromItsEnd();
    for (const bool stops : {false, true})
        retroAfterTheTempoMoved(stops);
    retroAfterASwitch();
    retroAfterATrackChange(1, 2, true);
    retroAfterATrackChange(1, 1, false);
    retroAfterATrackChange(0, 0, false);
    earlyOffsetAfterAChange(false);
    earlyOffsetAfterAChange(true);
    for (const bool stopped : {true, false})
    {
        earlyOffsetAcrossAGap(stopped, 2, true);
        earlyOffsetAcrossAGap(stopped, 1, false);
    }
    staysThroughBadPackets();
    for (const int period : {64, 256})
        for (const bool retroTake : {false, true})
            firstRoundOnTheGrid(period, retroTake);
    for (const int offset : {0, 100})
        masterGoesAway(offset);
    for (const int period : {64, 256})
        replacementOwnsItsFrames(period);
    controlsForAnotherTake();
    throughItsEffects();
    ringsOutWithItsSound();
    if (failures != 0)
    {
        std::printf("%d failed\n", failures);
        return 1;
    }
    std::printf("takes: all passed\n");
    return 0;
}
