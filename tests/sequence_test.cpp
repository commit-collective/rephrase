// Host test for layout A's sequence: its length, the place of each take's loops in it, and that it stands still.
#include "app/Sequence.h"

#include <cmath>
#include <cstddef>
#include <cstdio>
#include <memory>
#include <vector>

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

using gui::home::SequenceView;
using gui::home::TakeCell;
using Wait = SequenceView::Wait;

bool near(float a, float b)
{
    return std::fabs(a - b) < 0.01f;
}

float lengthOf(const std::vector<float>& rounds)
{
    return app::sequenceBeats(rounds);
}

struct Set
{
    std::unique_ptr<gui::home::TakesView> takes = std::make_unique<gui::home::TakesView>();
    SequenceView v;
    app::PadPage page;
    app::SequenceClock clock{true, 0, 0, false};
    double starts[16]{};

    TakeCell& cell(int pad) { return takes->cells[static_cast<std::size_t>(pad)]; }
    // A take heard on MAIN, whose loop started at a beat
    void play(int pad, float round, double start)
    {
        auto& c = cell(pad);
        c.state = TakeCell::State::Playing;
        c.onMain = true;
        c.beats = static_cast<int>(std::ceil(round));
        c.roundBeats = round;
        starts[pad] = start;
    }
    void at(double beat)
    {
        clock.bar = static_cast<std::int64_t>(std::floor(beat / 4));
        clock.phase = static_cast<float>(beat - 4 * std::floor(beat / 4));
        for (int i = 0; i < 16; ++i)
            if (auto& c = cell(i); c.state == TakeCell::State::Playing)
            {
                const double into = std::fmod(beat - starts[i] + 64 * static_cast<double>(c.roundBeats),
                                              static_cast<double>(c.roundBeats));
                c.progress = static_cast<float>(into / static_cast<double>(c.roundBeats));
            }
        app::fillSequence(v, *takes, page, clock);
    }
    const SequenceView::Row* row(int pad) const
    {
        for (int i = 0; i < v.rowCount; ++i)
            if (v.rows[static_cast<std::size_t>(i)].pad == pad)
                return &v.rows[static_cast<std::size_t>(i)];
        return nullptr;
    }
};

void lengths()
{
    CHECK(near(lengthOf({}), 16));
    CHECK(near(lengthOf({4}), 16));
    CHECK(near(lengthOf({32, 8, 4}), 32));
    CHECK(near(lengthOf({12}), 48));
    CHECK(near(lengthOf({12, 8}), 48));
    CHECK(near(lengthOf({20}), 20));            // 80 beats with 4 bars, too long
    CHECK(near(lengthOf({0.5f, 0.0625f}), 16)); // short loops
    CHECK(near(lengthOf({12, 20, 32}), 32));    // never together soon: the longest
    CHECK(near(lengthOf({128}), 128));
}

void places()
{
    Set s;
    s.play(0, 32, 8); // it leads: the sequence starts where it does
    s.play(3, 8, 10);
    s.play(5, 4, 8);
    s.at(8);
    CHECK(near(s.v.beats, 32) && near(s.v.at, 0) && s.v.rowCount == 3);
    CHECK(near(s.row(0)->first, 0) && near(s.row(0)->round, 32));
    CHECK(near(s.row(3)->first, -6)); // its loops start at 2, 10, 18 and 26
    CHECK(near(s.row(5)->first, 0));
    // It stands still while the playhead crosses, then starts over
    for (double beat = 8; beat < 104; beat += 0.13)
    {
        s.at(beat);
        CHECK(near(s.v.at, static_cast<float>(std::fmod(beat - 8, 32))));
        CHECK(near(s.row(0)->first, 0) && near(s.row(3)->first, -6) && near(s.row(5)->first, 0));
    }
    // A little jitter moves nothing, a real move does
    s.starts[3] = 10.05;
    s.at(50);
    CHECK(near(s.row(3)->first, -6));
    s.starts[3] = 11;
    s.at(51);
    CHECK(near(s.row(3)->first, -5));
    // The one it started with stays its start when another as long joins on a lower pad
    s.play(2, 32, 24);
    s.cell(2).state = TakeCell::State::Playing;
    s.at(60);
    CHECK(s.v.leads == 0 || near(s.v.at, 20));
    CHECK(near(s.row(0)->first, 0) && near(s.row(2)->first, -16));
}

void paused()
{
    Set s;
    s.play(0, 16, 0);
    s.at(5);
    CHECK(s.row(0)->heard);
    s.clock.paused = true;
    s.at(9);
    CHECK(s.v.moves);
    CHECK(near(s.v.at, 5) && ! s.row(0)->heard && s.row(0)->plays && near(s.row(0)->first, 0));
    // Without the bars it follows the longest take
    s.clock = {false, 0, 0, false};
    s.cell(0).progress = 0.5f;
    app::fillSequence(s.v, *s.takes, s.page, s.clock);
    CHECK(near(s.v.at, 8));
}

void waits()
{
    Set s;
    s.at(3);
    CHECK(! s.v.moves); // nothing to go through
    s.play(0, 16, 0);
    auto& armed = s.cell(1);
    armed.state = TakeCell::State::Armed;
    armed.beats = 8;
    armed.waitBeats = 2;
    s.at(6);
    const auto* r = s.row(1);
    CHECK(r != nullptr && r->wait == Wait::Records && ! r->plays && near(r->from, 8) && near(r->to, 16));
    armed.waiting = true; // no beats
    s.at(6);
    CHECK(s.row(1)->wait == Wait::Records && s.row(1)->waitBeats < 0 && near(s.row(1)->from, s.row(1)->to));
    armed.waiting = false;
    armed.state = TakeCell::State::Recording;
    armed.progress = 0.25f;
    s.at(10);
    r = s.row(1);
    CHECK(r->wait == Wait::Recording && near(r->from, 8) && near(r->to, 16) && near(r->waitBeats, 6));
    // Waiting to start, past the page's end: from its start again
    armed.state = TakeCell::State::Playing;
    armed.onMain = false;
    armed.launchBeats = 4;
    armed.roundBeats = 8;
    s.at(14);
    r = s.row(1);
    CHECK(r->wait == Wait::Starts && near(r->from, 2) && near(r->to, 10) && ! r->plays);
    // Recorded again while it plays: its loops stay
    armed.onMain = true;
    armed.launchBeats = -1;
    armed.next = TakeCell::State::Recording;
    armed.nextBeats = 4;
    armed.nextProgress = 0.5f;
    s.at(14);
    r = s.row(1);
    CHECK(r->plays && r->wait == Wait::Recording && near(r->from, 12) && near(r->to, 16));
    armed.next = TakeCell::State::Empty;
    armed.stopWait = true;
    s.at(14);
    CHECK(s.row(1)->wait == Wait::Stops);
    armed.stopWait = false;
    armed.stacked = true;
    s.at(14);
    CHECK(s.row(1)->wait == Wait::DropsOut);
    // A take that is neither heard nor about to be has no row, until it is selected
    s.cell(7).state = TakeCell::State::Playing;
    s.cell(7).roundBeats = 4;
    s.at(14);
    CHECK(s.row(7) == nullptr);
    s.takes->selected = 7;
    s.at(14);
    CHECK(s.row(7) != nullptr && ! s.row(7)->heard);
    s.takes->showSelected = false; // SELECTED TAKE off: only once it is about to be heard
    s.at(14);
    CHECK(s.row(7) == nullptr);
    s.cell(7).launchBeats = 2;
    s.at(14);
    CHECK(s.row(7) != nullptr);
}
} // namespace

int main()
{
    lengths();
    places();
    paused();
    waits();
    if (failures == 0)
        std::printf("sequence: all passed\n");
    return failures == 0 ? 0 : 1;
}
