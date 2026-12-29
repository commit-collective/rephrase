// The input's last bars (src/app/PastBars.h): where each starts, which are chosen, and where they end.
#include "app/PastBars.h"

#include <cmath>
#include <cstdio>

namespace
{
int failures = 0;
#define CHECK(cond)                                                                                                    \
    do                                                                                                                 \
    {                                                                                                                  \
        if (! (cond))                                                                                                  \
        {                                                                                                              \
            std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond);                                                 \
            ++failures;                                                                                                \
        }                                                                                                              \
    } while (0)

using app::PastBars;
using View = gui::home::CaptureView;

// A deck whose beats the bars follow, with a frame every 10 ms
struct Deck
{
    PastBars bars;
    PastBars::Input in;
    double bpm = 120, nextMs = 1000;
    std::uint32_t nextTrack = 1;
    int nextBar = 1;

    Deck()
    {
        in.nowMs = 990;
        in.deck = 2;
        in.track = 7;
    }
    double beatMs() const { return 60000 / bpm; }
    void frame()
    {
        in.nowMs += 10;
        if (in.nowMs >= nextMs)
        {
            in.clock = {true, nextMs, nextBar, bpm};
            in.trackBeat = nextTrack++;
            nextBar = nextBar % 4 + 1;
            nextMs += beatMs();
        }
        bars.follow(in);
    }
    void beats(int n)
    {
        for (const double until = nextMs + (n - 1) * beatMs(); in.nowMs < until;)
            frame();
    }
    // The bar that plays is 0, the one before it 1
    bool touch(int ago) { return bars.touch(-4.0 * ago); }
    View view() const
    {
        View v;
        bars.fill(v);
        return v;
    }
};

bool near(double a, double b, double by = 1e-3)
{
    return std::fabs(a - b) < by;
}

void theBars()
{
    Deck d;
    CHECK(! d.view().beats);
    d.beats(11); // on beat 3 of bar 3
    const auto v = d.view();
    CHECK(v.beats && v.kept.mark == View::Mark::Coming && ! v.kept.shown());
    CHECK(! d.touch(3) && ! d.bars.chosen() && d.touch(2) && d.bars.chosen());
    // The deck stops: nothing is left of them
    d.in.clock.valid = false;
    d.bars.follow(d.in);
    CHECK(! d.view().beats);

    // Followed from the middle of a bar: that one is not whole
    Deck late;
    late.nextBar = 3;
    late.beats(4);
    CHECK(! late.touch(1) && ! late.touch(0) && ! late.bars.last());
}

void chosen()
{
    Deck d;
    d.beats(26); // beat 2 of bar 7
    CHECK(! d.bars.chosen() && ! d.bars.span());
    CHECK(d.touch(3)); // bar 4: a take of a bar
    auto v = d.view();
    CHECK(v.kept.mark == View::Mark::Chosen && near(v.kept.from, -13) && near(v.kept.to, -9));
    const auto s = d.bars.span();
    CHECK(s && near(s->startMs, 1000 + 12 * 500) && near(s->endMs, 1000 + 16 * 500) && s->beats == 4);
    CHECK(s && s->barBeat == 1 && s->track[0] == 13 && s->track[3] == 16);
    CHECK(d.touch(3) && ! d.bars.chosen()); // again: let go

    // Two bars from the last whole one: they end where it does
    d.in.lengthBeats = 8;
    d.frame();
    CHECK(d.touch(1));
    v = d.view();
    CHECK(near(v.kept.from, -9.02) && near(v.kept.to, -1.02));
    // The one that plays cannot be in it, and what is chosen moves on with its bars
    CHECK(d.touch(1) && ! d.bars.chosen() && d.bars.last());
    CHECK(near(d.bars.span()->endMs, 1000 + 24 * 500));
    d.beats(4);
    v = d.view();
    CHECK(near(v.kept.from, -13) && near(v.kept.to, -5) && near(d.bars.span()->endMs, 1000 + 24 * 500));
    // Another length: from the same bar
    CHECK(d.touch(1) && near(d.view().kept.from, -9));
    d.in.lengthBeats = 2;
    d.frame();
    v = d.view();
    CHECK(near(v.kept.from, -5.02) && near(v.kept.to, -3.02) && d.bars.span()->barBeat == 1);
    // Out of what is shown: gone
    d.beats(36);
    CHECK(! d.bars.chosen());
    // The oldest bar shown is still one, the next beat lets it go
    Deck old;
    old.beats(40); // beat 4 of bar 10
    CHECK(! old.touch(7) && old.touch(6) && near(old.view().kept.from, -27));
    old.beats(1);
    CHECK(! old.bars.chosen());
    // Longer than what has played
    Deck young;
    young.in.lengthBeats = 16;
    young.beats(14);
    CHECK(! young.touch(1) && ! young.touch(6) && ! young.touch(8) && ! young.touch(-1) && ! young.bars.last());
}

// The tempo moves: a bar stays where it was heard
void tempo()
{
    Deck d;
    d.beats(9);
    d.bpm = 126;
    d.beats(8);
    CHECK(d.touch(2)); // the first at the new tempo, from the second beat on
    auto s = d.bars.span();
    const double endMs = 1000 + 9 * 500 + 3 * 60000 / 126.0;
    CHECK(near(s->endMs, endMs, 0.5) && near(s->startMs, 1000 + 8 * 500, 0.5) && s->track[0] == 9);
    CHECK(d.touch(2) && d.touch(3)); // the one before it, all at the old tempo
    s = d.bars.span();
    CHECK(near(s->startMs, 1000 + 4 * 500) && near(s->endMs, 1000 + 8 * 500) && s->track[0] == 5);
    // And it is known how many beats ago that was: the last one is beat 16, eight after its end
    CHECK(s->after == 8 && near(s->lastMs, 1000 + 9 * 500 + 7 * 60000 / 126.0, 0.5));
}

// Round a loop, and with packets lost: the beats the deck really played
void track()
{
    Deck d;
    d.in.loopBeats = 2;
    d.in.loopFirst = 5;
    d.beats(6);
    d.nextTrack = 5;
    d.beats(2);
    d.nextTrack = 5;
    d.beats(3);
    CHECK(d.touch(1));
    auto s = d.bars.span();
    CHECK(s && s->track[0] == 5 && s->track[1] == 6 && s->track[2] == 5 && s->track[3] == 6);

    Deck lost;
    lost.beats(5);
    lost.nextMs += 2 * 500; // two of them
    lost.nextTrack += 2;
    lost.nextBar = (lost.nextBar + 1) % 4 + 1;
    lost.beats(3);
    CHECK(lost.touch(1));
    s = lost.bars.span();
    CHECK(s && s->track[0] == 5 && s->track[1] == 6 && s->track[3] == 8);
}

void jumps()
{
    Deck d;
    d.beats(9);
    CHECK(d.bars.brokenMs() == 0 && near(d.bars.steadyMs().value_or(0), 1000));
    d.nextTrack = 41; // a hot cue, in time
    d.beats(1);
    CHECK(near(d.bars.brokenMs(), 1000 + 9 * 500) && d.view().beats);
    CHECK(near(d.bars.steadyMs().value_or(0), 1000 + 9 * 500));
    d.nextBar = 1; // one that is not: the bars start over
    d.beats(1);
    CHECK(d.bars.brokenMs() == 0 && d.view().beats && ! d.touch(1));

    // Into a loop of four beats on its third: known from its first on. Round it, nothing breaks
    Deck l;
    l.beats(10);
    l.in.loopBeats = 4;
    l.in.loopFirst = 9;
    l.beats(1);
    CHECK(near(l.bars.brokenMs(), 1000 + 8 * 500));
    l.beats(1);
    l.nextTrack = 9;
    l.beats(4);
    CHECK(near(l.bars.brokenMs(), 1000 + 8 * 500));
    // Another track or another input starts anew
    l.in.track = 8;
    l.frame();
    CHECK(! l.touch(1) && l.bars.brokenMs() == 0);
}

} // namespace

int main()
{
    theBars();
    chosen();
    tempo();
    track();
    jumps();
    if (failures == 0)
        std::printf("past bars: all passed\n");
    return failures == 0 ? 0 : 1;
}
