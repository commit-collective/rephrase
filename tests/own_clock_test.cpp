// Rephrase's own clock (app/OwnClock.h): it goes on from the master's beats, and the fader, RANGE, RESET and NUDGE.
#include "app/OwnClock.h"
#include "app/TapTempo.h"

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

using app::OwnClock;
bool near(double a, double b, double by = 1e-6)
{
    return std::fabs(a - b) < by;
}
// Where the clock is at `ms`, in beats from the first of the track
double place(OwnClock& c, double ms)
{
    const auto& b = c.run(ms);
    return b.trackBeat + (ms - b.beatMs) * b.bpm / 60000;
}

void alone() // with no master ever: 120 BPM from the first frame, on beat 1
{
    OwnClock c;
    CHECK(c.synced() && ! c.leads());
    auto b = c.run(1000);
    CHECK(c.leads() && b.barBeat == 1 && b.trackBeat == 1 && near(b.beatMs, 1000) && near(b.bpm, 120));
    b = c.run(1499);
    CHECK(near(b.beatMs, 1000)); // the same beat, sent once
    b = c.run(3010);
    CHECK(near(b.beatMs, 3000) && b.barBeat == 1 && b.trackBeat == 5);
}

void goesOn() // from the master's last beat, at its tempo
{
    OwnClock c;
    c.follow({5000, 3, 35, 125});
    CHECK(! c.leads());
    auto b = c.run(5000 + 480 * 2 + 10);
    CHECK(c.leads() && near(b.beatMs, 5960) && b.barBeat == 1 && b.trackBeat == 37 && near(b.bpm, 125));
    c.follow({7000, 2, 0, 126}); // back on the master, its place in the track not known
    CHECK(! c.leads());
    b = c.run(7001);
    CHECK(near(b.bpm, 126) && b.barBeat == 2 && b.trackBeat == 2);
}

void fader()
{
    OwnClock c;
    c.follow({0, 1, 1, 120});
    CHECK(c.fader(1023, 10)); // a master leads: only kept
    c.run(100);
    CHECK(near(c.tempo(), 120)); // the clock does not jump to where the fader is
    CHECK(! c.fader(900, 110) && near(c.tempo(), 120));
    const double before = place(c, 300);
    CHECK(c.fader(400, 300)); // past the middle: it holds
    CHECK(c.tempo() < 120 && near(place(c, 300), before));
    CHECK(c.fader(1023, 400) && near(c.tempo(), 132)); // 10 % at the end
    CHECK(c.fader(0, 500) && near(c.tempo(), 108));
    CHECK(! c.atReset());
    CHECK(c.fader(515, 600) && near(c.tempo(), 120)); // around the middle
    c.nextRange();
    CHECK(c.range() == 16);
    CHECK(c.fader(1023, 700) && near(c.tempo(), 139.2)); // it passed the tempo
    c.reset(800);
    CHECK(c.atReset() && near(c.tempo(), 120));
    CHECK(! c.fader(1000, 900) && near(c.tempo(), 120)); // from above, not there yet
    for (int i = 0; i < 3; ++i)
        c.nextRange();
    CHECK(c.range() == 10);
}

// RANGE skips one the tempo is outside of: the fader could never reach it
void rangeKeepsTheTempo()
{
    OwnClock c;
    c.follow({0, 1, 1, 120});
    c.run(100);
    CHECK(c.nextRange() && c.nextRange() && c.range() == 50);
    c.fader(500, 110);
    CHECK(c.fader(768, 120) && c.tempo() > 145);
    CHECK(! c.nextRange() && c.range() == 50);
    CHECK(c.fader(800, 130)); // and it still holds
    c.fader(624, 140);
    CHECK(c.tempo() > 131 && c.nextRange() && c.range() == 16); // about 10.3 % up
    CHECK(c.fader(1023, 150));                                  // it passed the tempo
    c.reset(170);
    CHECK(c.nextRange() && c.range() == 50);
}

void nudge()
{
    OwnClock c, still;
    c.run(0);
    still.run(0);
    c.nudge(1, 100);
    CHECK(place(c, 1100) > place(still, 1100) && near(c.tempo(), 120));
    c.nudge(0, 1100);
    const double ahead = place(c, 1100) - place(still, 1100);
    CHECK(near(ahead, 0.06)); // 3 % of the two beats it was held for
    CHECK(near(place(c, 9000) - place(still, 9000), ahead));
    c.nudge(-1, 9000);
    c.follow({9100, 1, 1, 125}); // the master takes over while it is held
    CHECK(near(c.run(9101).bpm, 125));
    c.nudge(0, 9200);
    CHECK(near(c.run(9201).bpm, 125));
}

void session() // a loaded session's tempo, only while nothing else set one
{
    OwnClock c;
    c.run(0);
    c.offer(128, 100);
    CHECK(near(c.run(200).bpm, 128) && c.atReset());
    c.offer(0, 300);
    CHECK(near(c.tempo(), 128));
    c.offer(126, 300);
    CHECK(near(c.tempo(), 126));
    c.follow({400, 1, 1, 124});
    c.run(500);
    c.offer(128, 500);
    CHECK(near(c.tempo(), 124));
}

void taps() // four taps are a tempo and its bar, and one far off starts over
{
    app::TapTempo t;
    CHECK(! t.tap(1000) && ! t.tap(1490) && ! t.tap(2010));
    const auto four = t.tap(2500);
    CHECK(four && near(four->bpm, 120) && four->barBeat == 4 && std::fabs(four->beatMs - 2500) < 10);
    const auto five = t.tap(3000);
    CHECK(five && near(five->bpm, 120) && five->barBeat == 1);
    CHECK(! t.tap(3250) && t.count() == 1); // twice as fast: another tempo
    CHECK(! t.tap(9000) && t.count() == 1);
    app::TapTempo longer;
    for (int i = 0; i < 40; ++i) // more than it keeps
    {
        const auto b = longer.tap(i * 480.0 + (i % 2 == 0 ? 3 : -3));
        CHECK(i < 3 ? ! b : b && near(b->bpm, 125) && b->barBeat == i % 4 + 1);
    }
}

void tapped() // the clock takes the tapped beat, and its beats never count back
{
    OwnClock c;
    c.run(0);
    CHECK(c.run(2100).trackBeat == 5); // 120 BPM
    c.tapped(100, 2050, 3, 2100);
    const auto now = c.run(2100);
    CHECK(near(now.bpm, 100) && near(now.beatMs, 2050) && now.barBeat == 3 && now.trackBeat == 7);
    CHECK(c.leads() && c.atReset());
    const auto next = c.run(2700);
    CHECK(near(next.beatMs, 2650) && next.barBeat == 4 && next.trackBeat == 8);
    c.offer(128, 2700); // a session does not change it
    CHECK(near(c.tempo(), 100));
}

void restarted() // from silence the next beat is the first of a bar, for every LAUNCH QUANTIZE
{
    OwnClock c;
    CHECK(! c.restart(0, 50)); // it does not lead yet
    c.run(0);
    c.run(2600);
    CHECK(c.restart(2600, 50));
    const auto before = c.run(2600);
    CHECK(near(before.beatMs, 2150) && before.barBeat == 4 && before.trackBeat == 16);
    CHECK(c.restart(2600, 50) && c.run(2649).barBeat == 4);
    const auto first = c.run(2650);
    CHECK(near(first.beatMs, 2650) && first.barBeat == 1 && first.trackBeat % 16 == 1);
    c.tapped(100, 2700, 2, 2700);
    CHECK(! c.restart(2800, 50) && c.run(2800).barBeat == 2); // tapped to the music around it
    c.follow({3000, 1, 1, 124});
    CHECK(! c.restart(3100, 50));
    c.run(3100);
    CHECK(c.restart(3100, 50));
}
} // namespace

int main()
{
    alone();
    goesOn();
    fader();
    rangeKeepsTheTempo();
    nudge();
    session();
    taps();
    tapped();
    restarted();
    if (failures == 0)
        std::printf("own clock: all passed\n");
    return failures == 0 ? 0 : 1;
}
