// The project clock and its quantized launches and stops (engine/Scheduler.h)
#include "engine/Scheduler.h"

#include <cmath>
#include <cstdio>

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
    } while (false)

// 120 BPM at 44.1 kHz, a downbeat at frame 1000
engine::Grid bars(std::int64_t packetNs = 1)
{
    engine::Grid g;
    g.valid = true;
    g.framesPerBeat = 22050;
    g.anchor = {1000, 1, 0};
    g.packetNs = packetNs;
    return g;
}

void withoutBars()
{
    engine::Scheduler s;
    CHECK(! s.hasBars() && s.bpm() == engine::ClockTempo::kStartBpm);
    s.requestLaunch(3, 5000);
    CHECK(s.launching(3) && ! s.launching(4) && ! s.stopping(3));
    CHECK(s.launchAt(3, 6000) == 6000); // at once, from the period: no bar to wait for
    CHECK(s.beatsToLaunch(3, 5000) < 0);
}

void onTheBar()
{
    engine::Scheduler s;
    s.setClock(bars());
    CHECK(s.hasBars() && s.bpm() == 120);
    s.requestLaunch(0, 2000);
    CHECK(s.launchAt(0, 2000) == 1000 + 4 * 22050); // the next bar
    CHECK(s.beatsToLaunch(0, 1000 + 2 * 22050) == 2);
    s.requestStop(1, 1000 + 4 * 22050 + 10);
    CHECK(s.stopAt(1, 2000) == 1000 + 8 * 22050);
    s.cancelLaunch(0);
    s.cancelStop(1);
    CHECK(! s.launching(0) && ! s.stopping(1));
    // Asked on the anchor's own packet, sent again a little later: that bar is gone by, the next one
    s.requestLaunch(2, 1000);
    CHECK(s.launchAt(2, 900) == 1000 + 4 * 22050);
}

// The master loops 4 beats: 4 BARS falls on the loop's first beat, a bar it reaches
void shortLoop()
{
    engine::Scheduler s;
    s.setLaunchBeats(16);
    engine::Grid g = bars();
    g.anchor = {1000, 3, 7}; // beat 7 of a loop over beats 5 to 8
    g.loopFirst = 5;
    g.loopBeats = 4;
    s.setClock(g);
    s.requestLaunch(0, 2000);
    CHECK(s.launchAt(0, 2000) == 1000 + 2 * 22050);
    g.loopBeats = 32; // a long one reaches beat 17, its next 4 bars
    s.setClock(g);
    CHECK(s.launchAt(0, 2000) == 1000 + 10 * 22050);
}

// A bar that fell before the period was another master's: the new one's next bar from the period
void newMaster()
{
    engine::Scheduler s;
    s.setClock(bars());
    s.requestLaunch(5, 2000);
    auto later = bars(2'000'000'000);
    later.anchor.frame = 200000;
    s.setClock(later);
    CHECK(s.launchAt(5, 210000) == 200000 + 4 * 22050);
}

// A downbeat between two frames falls on the frame it rounds to, in whichever period asks. A bar that rounds to a frame
// before the period was missed and waits for the next one.
void fractionalDownbeat()
{
    for (const int period : {64, 256})
        for (const double downbeat : {63999.75, 64000 - 0.49, 64000 - 0.51})
        {
            auto g = bars(0);
            g.anchor = {downbeat - 2 * 22050, 3, 0}; // two beats before the downbeat
            engine::Scheduler s;
            s.setClock(g);
            s.requestLaunch(0, 62000);
            s.requestStop(1, 62000);
            const std::int64_t on = std::llround(downbeat);
            const auto before = static_cast<std::uint64_t>(64000 - period);
            CHECK(s.launchAt(0, before) == on && s.stopAt(1, before) == on);
            if (on >= 64000)
                CHECK(s.launchAt(0, 64000) == on && s.stopAt(1, 64000) == on);
            else // fell in the period before: missed if that period did not play it
                CHECK(s.launchAt(0, 64000) == std::llround(downbeat + 4 * 22050));
        }
}

// The master goes away with a launch and a stop waiting: they fall at once, at the period's first frame
void masterGone()
{
    engine::Scheduler s;
    auto g = bars(0);
    s.setClock(g);
    s.requestLaunch(0, 62000);
    s.requestStop(1, 62000);
    g.valid = false;
    s.setClock(g);
    CHECK(s.launchAt(0, 63000) == 63000 && s.stopAt(1, 63000) == 63000);
    // Back before the period: the next bar from the request
    s.requestLaunch(2, 62000);
    s.setClock(bars(0));
    CHECK(s.launchAt(2, 62100) == 1000 + 4 * 22050);
}

// A request with a quantize of its own, and the switch's carried over to the launch it brings
void ownQuantize()
{
    engine::Scheduler s;
    s.setRate(44100);
    s.setLaunchBeats(16);
    s.setClock(bars());
    s.requestSwitch(0, 1000 + 22050, 1);
    s.requestStop(1, 1000 + 1.5 * 22050, 1);
    s.requestLaunch(2, 1000 + 22050);
    s.launchOnSwitch(0);
    CHECK(s.switchAt(0, 0) == s.launchAt(0, 0) && s.stopAt(1, 0) == s.switchAt(0, 0) + 22050);
    CHECK(s.launchAt(2, 0) > s.stopAt(1, 0));
}

// Asked at once: it falls where it is asked, and its top stays on the bar. Beats of its own, the cue's end and a bar
// that is nearly there still wait.
void atOnce()
{
    engine::Scheduler s;
    s.setClock(bars());
    s.requestLaunch(0, 30000);
    const double bar = s.launchBar(0, 30000);
    s.setAtOnce(true);
    s.requestLaunch(1, 30000);
    CHECK(s.launchAt(1, 30000) == 30000 && s.launchBar(1, 30000) == bar && s.beatsToLaunch(1, 30000) == 0);
    CHECK(s.launchAt(1, 30064) == 30064 && s.launchBar(1, 30064) == bar);
    CHECK(s.launchAt(0, 30000) == std::llround(bar)); // asked before
    s.requestStop(1, 30000);
    s.requestStop(2, 30000, 1);
    CHECK(s.stopAt(1, 30000) == 30000 && s.stopAt(2, 30000) > 30000);
    s.requestCueEnd(30000);
    CHECK(s.cueEndAt(30000) == std::llround(bar));
    s.requestLoop(30000);
    CHECK(s.loopAt(30000) == 30000 && std::fabs(s.beatsFromLoop(30000) - (bar - 30000) / bars().framesPerBeat) < 1e-9);
    s.requestLaunch(3, bar - 1000);
    CHECK(s.launchAt(3, static_cast<std::uint64_t>(bar) - 1000) == std::llround(bar));
    // Decided as it is asked: a clock that moves the bar away since leaves it waiting
    s.requestLaunch(4, bar - 3440);
    auto later = bars();
    later.anchor.frame += 220;
    s.setClock(later);
    CHECK(s.launchAt(4, static_cast<std::uint64_t>(bar) - 3440) >= std::llround(bar));
}

// The tempo stays when the source stops: what the timeline scales by
void keptTempo()
{
    engine::ClockTempo t;
    t.update(false, 140);
    CHECK(t.bpm() == engine::ClockTempo::kStartBpm);
    t.update(true, 140);
    t.update(false, 0);
    CHECK(t.bpm() == 140);

    engine::Scheduler s;
    auto g = bars();
    g.framesPerBeat = 44100 * 60.0 / 125;
    s.setClock(g);
    g.valid = false;
    s.setClock(g);
    CHECK(! s.hasBars() && s.bpm() > 124.99 && s.bpm() < 125.01);
}
} // namespace

int main()
{
    withoutBars();
    onTheBar();
    shortLoop();
    newMaster();
    ownQuantize();
    keptTempo();
    atOnce();
    fractionalDownbeat();
    masterGone();
    if (failures == 0)
        std::printf("scheduler: all passed\n");
    return failures == 0 ? 0 : 1;
}
