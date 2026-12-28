// The input's last bars (src/app/PastBars.h): where each starts, which are chosen, and where they end.
#include "app/PastBars.h"

#include <cmath>
#include <cstdio>
#include <memory>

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
        in.columns = std::llround(in.nowMs / app::WaveHistory::kColumnMs);
        if (in.nowMs >= nextMs)
        {
            in.clock = {true, nextMs, nextBar, bpm};
            in.trackBeat = nextTrack++;
            nextBar = nextBar % 4 + 1;
            nextMs += beatMs();
        }
        in.positionMs = in.nowMs - 1000;
        bars.follow(in);
    }
    void beats(int n)
    {
        for (const double until = nextMs + (n - 1) * beatMs(); in.nowMs < until;)
            frame();
    }
    View view(const app::WaveHistory* h = nullptr, const prolink::TrackWave* t = nullptr) const
    {
        View v;
        bars.fill(v, h, t);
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
    auto v = d.view();
    CHECK(v.beats && v.bars[7].known && near(v.bars[7].share, 0.5, 0.02));
    CHECK(v.bars[5].known && v.bars[5].share == 1 && ! v.bars[4].known && v.mark == View::Mark::None);
    // The deck stops: nothing is left of them
    d.in.clock.valid = false;
    d.bars.follow(d.in);
    CHECK(! d.view().beats);

    // Followed from the middle of a bar: that one is not whole
    Deck late;
    late.nextBar = 3;
    late.beats(4);
    v = late.view();
    CHECK(! v.bars[6].known && v.bars[7].known && ! late.bars.touch(6));
}

void chosen()
{
    Deck d;
    d.beats(26); // beat 2 of bar 7
    CHECK(! d.bars.chosen() && ! d.bars.span());
    CHECK(d.bars.touch(4)); // bar 4: a take of a bar
    auto v = d.view();
    CHECK(v.mark == View::Mark::Chosen && v.from == 16 && v.to == 20);
    const auto s = d.bars.span();
    CHECK(s && near(s->startMs, 1000 + 12 * 500) && near(s->endMs, 1000 + 16 * 500) && s->beats == 4);
    CHECK(s && s->barBeat == 1 && s->track[0] == 13 && s->track[3] == 16);
    CHECK(d.bars.touch(4) && ! d.bars.chosen()); // again: let go

    // Two bars from the last whole one: they end where it does
    d.in.lengthBeats = 8;
    d.frame();
    CHECK(d.bars.touch(6));
    v = d.view();
    CHECK(v.from == 20 && v.to == 28);
    // The one that plays cannot be in it, and what is chosen moves on with its bars
    CHECK(d.bars.touch(6) && d.bars.touch(7));
    CHECK(near(d.bars.span()->endMs, 1000 + 24 * 500));
    d.beats(4);
    v = d.view();
    CHECK(v.from == 16 && v.to == 24 && near(d.bars.span()->endMs, 1000 + 24 * 500));
    // Another length: from the same bar
    CHECK(d.bars.touch(6) && d.view().from == 20);
    d.in.lengthBeats = 2;
    d.frame();
    v = d.view();
    CHECK(v.from == 24 && v.to == 26 && d.bars.span()->barBeat == 1);
    // Out of what is shown: gone
    d.beats(36);
    CHECK(! d.bars.chosen());
    // The oldest bar shown is still one, the next beat lets it go
    Deck old;
    old.beats(40); // beat 4 of bar 10
    CHECK(old.bars.touch(0) && old.view().from == 0);
    old.beats(1);
    CHECK(! old.bars.chosen());
    // Longer than what has played
    Deck young;
    young.in.lengthBeats = 16;
    young.beats(14);
    CHECK(! young.bars.touch(6) && ! young.bars.touch(1) && ! young.bars.touch(-1) && ! young.bars.touch(8));
}

// The tempo moves: a bar stays where it was heard
void tempo()
{
    Deck d;
    d.beats(9);
    d.bpm = 126;
    d.beats(8);
    CHECK(d.bars.touch(5)); // the first at the new tempo, from the second beat on
    auto s = d.bars.span();
    const double endMs = 1000 + 9 * 500 + 3 * 60000 / 126.0;
    CHECK(near(s->endMs, endMs, 0.5) && near(s->startMs, 1000 + 8 * 500, 0.5) && s->track[0] == 9);
    CHECK(d.bars.touch(5) && d.bars.touch(4)); // the one before it, all at the old tempo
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
    CHECK(d.bars.touch(6));
    auto s = d.bars.span();
    CHECK(s && s->track[0] == 5 && s->track[1] == 6 && s->track[2] == 5 && s->track[3] == 6);

    Deck lost;
    lost.beats(5);
    lost.nextMs += 2 * 500; // two of them
    lost.nextTrack += 2;
    lost.nextBar = (lost.nextBar + 1) % 4 + 1;
    lost.beats(3);
    CHECK(lost.bars.touch(6));
    s = lost.bars.span();
    CHECK(s && s->track[0] == 5 && s->track[1] == 6 && s->track[3] == 8);
}

void jumps()
{
    Deck d;
    d.beats(9);
    CHECK(d.bars.brokenMs() == 0);
    d.nextTrack = 41; // a hot cue, in time
    d.beats(1);
    CHECK(near(d.bars.brokenMs(), 1000 + 9 * 500) && d.view().beats);
    d.nextBar = 1; // one that is not: the bars start over
    d.beats(1);
    CHECK(d.bars.brokenMs() == 0 && d.view().beats && ! d.view().bars[6].known);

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
    CHECK(! l.view().bars[6].known && l.bars.brokenMs() == 0);
}

void waves()
{
    auto history = std::make_unique<app::WaveHistory>();
    Deck d;
    d.beats(9);
    // Loud in the bar before, quiet in this one
    const auto from = std::llround(5000 / app::WaveHistory::kColumnMs);
    for (std::int64_t i = 0; i < d.in.columns; ++i)
        history->push({static_cast<std::uint8_t>(i >= from ? 40 : 200), 0, 0, 0});
    auto v = d.view(history.get());
    CHECK(v.bars[6].wave[45].level == 200 && v.bars[7].wave[45].level == 0);
    // From the track instead: 100 columns a second, loud in its first bar
    prolink::TrackWave track;
    track.perSecond = 100;
    track.columns.assign(1000, {10, 0, 0, 0});
    for (std::size_t i = 0; i < 200; ++i)
        track.columns[i].level = 250;
    v = d.view(history.get(), &track);
    CHECK(v.bars[5].wave[45].level == 250 && v.bars[6].wave[45].level == 10);
}
} // namespace

int main()
{
    theBars();
    chosen();
    tempo();
    track();
    jumps();
    waves();
    if (failures == 0)
        std::printf("past bars: all passed\n");
    return failures == 0 ? 0 : 1;
}
