// The timeline's contents: the master's bars around now, the input's loudness in the past, the takes as clips.
#include "app/Timeline.h"
#include "gui/screens/home/HomeLayout.h"

#include <cmath>
#include <cstdio>
#include <utility>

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

bool near(double a, double b, double within = 1e-3)
{
    return std::fabs(a - b) <= within;
}

using gui::home::TakeCell;
using Clip = gui::home::TimelineView::Clip;

void history()
{
    app::PeakHistory h;
    CHECK(h.loudest(0, 10) == 0.0f);
    for (int i = 0; i < 10; ++i)
        h.push(static_cast<float>(i) / 10); // the newest is 0.9
    CHECK(near(h.loudest(0, 0), 0.9f) && near(h.loudest(5, 7), 0.4f));
    CHECK(near(h.loudest(9, 50), 0.0f)); // older than what is held
}

void barsAndPast()
{
    app::PeakHistory h;
    for (int i = 0; i < 1000; ++i)
        h.push(i == 899 ? 1.0f : 0.1f); // loud one second ago
    gui::home::TimelineView v;
    app::TimelineInput in;
    in.nowMs = 10000;
    in.master = {true, 9750, 3, 120}; // beat 3 came a quarter of a second ago: now is beat 3.5 of the bar
    in.history = &h;
    app::fillTimeline(v, in);
    CHECK(v.beats && near(v.phase, 2.5f));
    CHECK(near(v.backBeats, 16) && near(v.aheadBeats, 16) && v.nowPx == gui::home::kTimelinePx / 2);
    // A second is two beats, a sixteenth of the width before now
    const auto second = static_cast<std::size_t>(v.nowPx - gui::home::kTimelinePx / 16);
    CHECK(near(v.past[second - 1], 1.0f) || near(v.past[second], 1.0f));
    CHECK(near(v.past[200], 0.1f) && near(v.past[340], 0.1f) && near(v.past[359], 0.1f));

    // A lane for each deck on the link, its own bar: deck 3 had its downbeat half a second ago
    in.decks[2].number = 3;
    in.decks[2].clock = {true, 9500, 1, 120};
    in.decks[2].input = true;
    in.decks[0].number = 1; // on the link, no beats
    app::fillTimeline(v, in);
    CHECK(v.laneCount == 2 && v.lanes[0].number == 1 && ! v.lanes[0].beats);
    CHECK(v.lanes[1].number == 3 && v.lanes[1].beats && v.lanes[1].input && near(v.lanes[1].phase, 1.0f));
    // Deck 3 plays at 128 against the master's 120: its beats are shorter
    in.decks[2].clock.bpm = 128;
    app::fillTimeline(v, in);
    CHECK(near(v.lanes[1].beatScale, 120.0f / 128) && ! v.lanes[1].hasWave);
    // Its track: one second loud from 2 s, it is at 1.5 s. Half a second ahead is one beat at 120
    prolink::TrackWave w;
    w.perSecond = 150;
    w.heights.assign(150 * 4, 0);
    for (int i = 300; i < 450; ++i)
        w.heights[static_cast<std::size_t>(i)] = 31;
    in.decks[2].wave = &w;
    in.decks[2].positionMs = 1500;
    app::fillTimeline(v, in);
    {
        const auto& l = v.lanes[1];
        const float perBeat = static_cast<float>(gui::home::kTimelinePx) / 32;
        const auto at = [&](float beats)
        { return l.wave[static_cast<std::size_t>(std::lround(static_cast<float>(v.nowPx) + beats * perBeat))]; };
        CHECK(l.hasWave && near(at(-0.5f), 0) && near(at(1.2f), 1) && near(at(2.8f), 1) && near(at(3.3f), 0));
        // At +6 % pitch, it comes sooner
        in.decks[2].rate = 1.06;
        app::fillTimeline(v, in);
        CHECK(near(at(0.97f), 1) && near(at(2.9f), 0));
        in.decks[2].rate = 1;
    }
    in.decks[2].wave = nullptr;
    in.decks[2].clock.bpm = 120;

    // Drawn narrower, now moves with the width
    in.widthPx = 470;
    app::fillTimeline(v, in);
    CHECK(v.widthPx == 470 && v.nowPx == 235);
    in.widthPx = gui::home::kTimelinePx;

    in.backBars = 2;
    in.aheadBars = 6;
    in.master.valid = false; // the scale of 120 BPM, no bars
    app::fillTimeline(v, in);
    CHECK(! v.beats && v.nowPx == gui::home::kTimelinePx / 4 && near(v.phase, 0));
}

// A take on MAIN that starts again in 2 beats plays on until then
void restarting()
{
    gui::home::TakesView takes;
    auto& air = takes.cells[0];
    air.state = TakeCell::State::Playing;
    air.onMain = air.startWait = true;
    air.beats = 8;
    air.progress = 0.5f;
    air.launchBeats = 2;
    gui::home::TimelineView v;
    app::TimelineInput in;
    in.master = {true, 0, 1, 120};
    in.takes = &takes;
    in.transport.state = gui::home::TransportView::State::Playing;
    app::fillTimeline(v, in);
    CHECK(v.clipCount == 2 && near(v.clips[0].from, 0) && near(v.clips[0].to, 2) && near(v.clips[0].roundStart, -4));
    CHECK(near(v.clips[1].from, 2) && near(v.clips[1].roundStart, 2) && ! v.clips[0].silent && ! v.clips[1].silent);
}

// A take nobody hears stands still at its top. One that waits to start in the headphones begins on its bar.
void unheard()
{
    gui::home::TakesView takes;
    auto& c = takes.cells[0];
    c.state = TakeCell::State::Playing;
    c.beats = 8;
    c.progress = 0.5f;
    gui::home::TimelineView v;
    app::TimelineInput in;
    in.master = {true, 0, 1, 120};
    in.takes = &takes;
    app::fillTimeline(v, in);
    CHECK(! gui::home::showsPlace(c));
    CHECK(v.clipCount == 1 && v.clips[0].silent && near(v.clips[0].roundStart, 0));
    c.cueWait = true;
    c.cueBeats = 3;
    app::fillTimeline(v, in);
    CHECK(! gui::home::showsPlace(c));
    CHECK(v.clipCount == 1 && ! v.clips[0].silent && near(v.clips[0].from, 3) && near(v.clips[0].roundStart, 3));
    c.cueWait = false;
    c.cueBeats = -1;
    c.inPhones = true;
    app::fillTimeline(v, in);
    CHECK(gui::home::showsPlace(c));
    CHECK(v.clipCount == 1 && ! v.clips[0].silent && near(v.clips[0].roundStart, -4));
}

void clips()
{
    gui::home::TakesView takes;
    auto& air = takes.cells[4]; // pad 5: on air, a quarter through its 4 beats
    air.state = TakeCell::State::Playing;
    air.onMain = true;
    air.beats = 4;
    air.progress = 0.25f;
    auto& cued = takes.cells[1]; // pad 2: in the headphones, starts in 2 beats
    cued.state = TakeCell::State::Playing;
    cued.inPhones = cued.startWait = true;
    cued.beats = 8;
    cued.launchBeats = 2;
    auto& rec = takes.cells[9]; // pad 10: recording, half of 4 beats
    rec.state = TakeCell::State::Recording;
    rec.beats = 4;
    rec.progress = 0.5f;
    auto& more = takes.cells[12]; // pad 13: in the headphones, on the last row
    more.state = TakeCell::State::Playing;
    more.inPhones = true;
    more.beats = 4;

    gui::home::TimelineView v;
    app::TimelineInput in;
    in.nowMs = 10000;
    in.master = {true, 10000, 1, 120};
    in.takes = &takes;
    in.transport.state = gui::home::TransportView::State::Playing;
    in.cuts[4] = {10000 - 6000, 10000 - 4000}; // cut 12 to 8 beats ago
    app::fillTimeline(v, in);

    // A row each, by pad: 2, 5, 10, 13
    CHECK(v.rowCount == 4);
    int rows[4] = {0, 0, 0, 0}, plays5 = 0, plays2 = 0;
    for (int k = 0; k < v.clipCount; ++k)
    {
        const auto& c = v.clips[static_cast<std::size_t>(k)];
        CHECK(c.from >= -16 && c.to <= 16 && c.from < c.to);
        ++rows[c.row];
        if (c.pad == 13)
            CHECK(c.row == 3);
        if (c.pad == 10)
            CHECK(c.row == 2 && ((c.kind == Clip::Kind::Recording && near(c.from, -2) && near(c.to, 0)) ||
                                 (c.kind == Clip::Kind::Coming && near(c.from, 0) && near(c.to, 2))));
        if (c.pad == 5)
        {
            CHECK(c.row == 1 && c.onMain && ! c.silent);
            if (c.kind == Clip::Kind::Cut)
                CHECK(near(c.from, -12) && near(c.to, -8));
            else if (c.kind == Clip::Kind::Plays && plays5++ == 0)
                CHECK(near(c.roundStart, -1) && near(c.roundBeats, 4) && near(c.from, 0) && near(c.to, 16));
        }
        if (c.pad == 2)
        {
            CHECK(c.row == 0 && c.kind == Clip::Kind::Plays);
            if (plays2++ == 0)
                CHECK(near(c.from, 2) && near(c.to, 16) && near(c.roundBeats, 8));
        }
    }
    CHECK(rows[2] == 2 && rows[3] == 1 && plays5 == 1 && plays2 == 1);
    // A take of one beat across 16 bars ahead takes one clip, whatever the span
    in.aheadBars = 16;
    air.beats = 1;
    app::fillTimeline(v, in);
    CHECK(v.clipCount <= gui::home::TimelineView::kMaxClips);
    int playing = 0;
    for (int k = 0; k < v.clipCount; ++k)
        playing += v.clips[static_cast<std::size_t>(k)].kind == Clip::Kind::Plays;
    CHECK(playing == 3);
    // LENGTH halved: its rounds are drawn at their own length
    air.beats = 4;
    air.roundBeats = 2;
    app::fillTimeline(v, in);
    for (int k = 0; k < v.clipCount; ++k)
        if (const auto& c = v.clips[static_cast<std::size_t>(k)]; c.pad == 5 && c.kind == Clip::Kind::Plays)
            CHECK(near(c.roundBeats, 2) && near(c.roundStart, -0.5f));
    air.roundBeats = 0;
    // Sixteen takes: eight rows, the selected one and those heard first, the rest counted
    for (auto& cell : takes.cells)
        if (cell.state == TakeCell::State::Empty)
        {
            cell.state = TakeCell::State::Playing;
            cell.beats = 4;
            cell.inPhones = true;
        }
    for (int i = 2; i < 16; ++i) // heard: pad 2 cued, pad 5 on MAIN and pad 13
        takes.cells[static_cast<std::size_t>(i)].inPhones = i == 12;
    takes.cells[15].next = TakeCell::State::Armed; // pad 16 recorded again, not heard
    const int selected = takes.selected;
    takes.selected = 7;
    app::fillTimeline(v, in);
    CHECK(v.rowCount == gui::home::kShownRows && v.hiddenTakes == 16 - gui::home::kShownRows);
    CHECK(v.clipCount <= gui::home::TimelineView::kMaxClips);
    bool seen[16]{};
    int lastRowPad[gui::home::kShownRows]{};
    for (int k = 0; k < v.clipCount; ++k)
    {
        const auto& c = v.clips[static_cast<std::size_t>(k)];
        seen[c.pad - 1] = true;
        lastRowPad[c.row] = c.pad;
    }
    CHECK(seen[7] && seen[9] && seen[15] && seen[1] && seen[4] && seen[12]); // selected, recording, heard
    takes.cells[15].next = TakeCell::State::Empty;
    for (int r = 1; r < gui::home::kShownRows; ++r)
        CHECK(lastRowPad[r] > lastRowPad[r - 1]); // still in pad order
    takes.selected = selected;
    for (int i = 0; i < 16; ++i) // all heard again but pad 5, which is on MAIN
        takes.cells[static_cast<std::size_t>(i)].inPhones = i != 4;

    // Paused, the take on MAIN is silent. Out of the headphones, a stopped take is too.
    in.transport.state = gui::home::TransportView::State::Paused;
    app::fillTimeline(v, in);
    for (int k = 0; k < v.clipCount; ++k)
    {
        const auto& c = v.clips[static_cast<std::size_t>(k)];
        if (c.kind == Clip::Kind::Plays)
            CHECK(c.silent == (c.pad == 5));
    }
    takes.cells[12].inPhones = false;
    in.transport.state = gui::home::TransportView::State::Playing;
    app::fillTimeline(v, in);
    for (int k = 0; k < v.clipCount; ++k)
    {
        const auto& c = v.clips[static_cast<std::size_t>(k)];
        if (c.kind == Clip::Kind::Plays)
            CHECK(c.silent == (c.pad == 13));
    }
}
// MAIN's output in the past, as LINE IN's: what Rephrase played a beat ago shows a beat left of now
void output()
{
    app::PeakHistory main;
    for (int i = 0; i < 100; ++i) // a loud second, then half a second of silence
        main.push(0.8f);
    for (int i = 0; i < 50; ++i)
        main.push(0);
    gui::home::TimelineView v;
    app::TimelineInput in;
    in.nowMs = 10000;
    in.master = {true, 10000, 1, 120};
    in.output = &main;
    app::fillTimeline(v, in);
    const float perBeat = static_cast<float>(gui::home::kTimelinePx) / 32;
    const auto at = [&](float beats)
    { return v.output[static_cast<std::size_t>(std::lround(static_cast<float>(v.nowPx) - beats * perBeat))]; };
    CHECK(near(at(0.5f), 0) && near(at(2), 0.8f) && near(at(3.5f), 0) &&
          near(v.past[static_cast<std::size_t>(v.nowPx - 30)], 0));
}

// A touch on a deck's tile in A and C, on its lane in B
void deckTouch()
{
    using gui::home::deckAt;
    using gui::home::Layout;
    // A touch selects a take: its row on A's timeline, its pad in C, its miniature pad in A and B
    {
        gui::home::TimelineView tv;
        tv.rowCount = 2;
        tv.clipCount = 2;
        tv.clips[0].pad = 3;
        tv.clips[0].row = 0;
        tv.clips[1].pad = 9;
        tv.clips[1].row = 1;
        const auto rows = gui::home::timelineRowsBox(false);
        const auto second = gui::home::rowBox(rows, 2, 1);
        CHECK(gui::home::takeAt(Layout::Timeline, tv, false, 200, static_cast<int>(second.y + 2)) ==
              8); // clip pads count from 1, takes from 0
        CHECK(gui::home::takeAt(Layout::Timeline, tv, false, 200, static_cast<int>(rows.y + 2)) == 2);
        CHECK(gui::home::takeAt(Layout::Timeline, tv, false, 200, 170) == -1); // the input's lane
        CHECK(gui::home::takeAt(Layout::Lanes, tv, false, 200, static_cast<int>(second.y + 2)) == -1);
        const auto pad1 = gui::home::bigPadBox(gui::home::kBigPadsBox, 0);
        CHECK(pad1.y > gui::home::bigPadBox(gui::home::kBigPadsBox, 12).y); // pad 1 at the bottom
        CHECK(gui::home::takeAt(Layout::Pads, tv, false, static_cast<int>(pad1.x + 5), static_cast<int>(pad1.y + 5)) ==
              0);
        const auto mini = gui::home::miniPadBox(5);
        CHECK(gui::home::takeAt(Layout::Lanes, tv, false, static_cast<int>(mini.x + 3), static_cast<int>(mini.y + 3)) ==
              5);
    }
    // Lengths in beats, the number alone
    CHECK(gui::home::beatsText(0.25f) == "1/4" && gui::home::beatsText(0.5f) == "1/2" &&
          gui::home::beatsText(1) == "1" && gui::home::beatsText(32) == "32" && gui::home::beatsText(0.75f) == "3/4" &&
          gui::home::beatsText(1.5f) == "1 1/2" && gui::home::beatsText(2.0625f) == "2 1/16");
    // SAMPLING gives the input's lane more of the timeline than performing
    CHECK(gui::home::inputLaneShare(true) > gui::home::inputLaneShare(false));
    // The IN meter switches the input monitor in every layout, and OUT, beside it, does not
    for (const Layout l : {Layout::Timeline, Layout::Lanes, Layout::Pads})
    {
        const auto in = gui::home::meterBox(l, 0), out = gui::home::meterBox(l, 1);
        const int x = static_cast<int>(in.x + in.w / 2), y = static_cast<int>(in.y + in.h / 2);
        CHECK(gui::home::inMeterAt(l, x, y));
        CHECK(! gui::home::inMeterAt(l, static_cast<int>(out.x + out.w / 2), y));
        CHECK(! gui::home::inMeterAt(l, x, 60));
        CHECK(gui::home::meterBox(l, 1).x >= gui::home::meterBox(l, 0).x + gui::home::kMeterW);
    }
    gui::home::TimelineView t;
    const auto mid = [](int i)
    {
        const auto b = gui::home::tileBox(i);
        return std::pair{static_cast<int>(b.x + b.w / 2), static_cast<int>(b.y + b.h / 2)};
    };
    CHECK(deckAt(Layout::Timeline, t, mid(0).first, mid(0).second) == 1);
    CHECK(deckAt(Layout::Pads, t, mid(2).first, mid(2).second) == 3);
    CHECK(deckAt(Layout::Timeline, t, mid(4).first, mid(4).second) == 0); // Rephrase's own tile
    CHECK(deckAt(Layout::Timeline, t, mid(0).first, 200) == 0);
    t.laneCount = 2;
    t.lanes[0].number = 2;
    t.lanes[1].number = 4;
    const auto second = gui::home::laneBox(1, 2);
    CHECK(deckAt(Layout::Lanes, t, 300, static_cast<int>(second.y + 5)) == 4);
    CHECK(deckAt(Layout::Lanes, t, 300, static_cast<int>(gui::home::laneBox(0, 2).y + 5)) == 2);
    CHECK(deckAt(Layout::Lanes, t, 300, static_cast<int>(gui::home::outputLaneBox().y + 5)) == 0);
}

// The bars are counted as now passes them, so a bar keeps its shade as it scrolls by
void barCount()
{
    gui::home::TimelineView v;
    app::TimelineInput in;
    const auto at = [&](double ms, int barBeat)
    {
        in.nowMs = ms;
        in.master = {true, ms - 100, barBeat, 120};
        app::fillTimeline(v, in);
        return v.bar;
    };
    const auto first = at(1000, 3);
    CHECK(at(1500, 4) == first && at(2000, 1) == first + 1 && at(2500, 2) == first + 1);
    CHECK(at(3000, 3) == first + 1 && at(3500, 4) == first + 1 && at(4000, 1) == first + 2);
    CHECK(at(4100, 4) == first + 1); // the deck went back a bar
}

// The A B C boxes in Rephrase's own tile, with a little slack for a finger
void layoutBoxes()
{
    using gui::home::layoutAt, gui::home::layoutBox;
    for (int i = 0; i < gui::home::kLayouts; ++i)
    {
        const auto b = layoutBox(i);
        const int x = static_cast<int>(b.x + b.w / 2), y = static_cast<int>(b.y + b.h / 2);
        CHECK(layoutAt(x, y) == i);
        CHECK(layoutAt(x, static_cast<int>(b.y + b.h) + 2) == i); // just below, within the slack
        CHECK(layoutAt(x, static_cast<int>(b.y + b.h) + 12) == -1);
    }
    const auto first = layoutBox(0);
    CHECK(layoutAt(static_cast<int>(first.x) - 10, static_cast<int>(first.y + 5)) == -1);
}
} // namespace

// The retro range and the input's switches, in beats from now on the input's lane
void retroAndSwitches()
{
    gui::home::TimelineView v;
    app::TimelineInput in;
    in.nowMs = 10000;
    in.master = {true, 9750, 3, 120};
    in.retro = {8000, 9500};    // 4 beats to 1 beat ago at 120
    in.switches[0] = {7000, 1}; // 6 beats ago, to deck 1
    in.switches[1] = {1000, 2}; // beyond the 16 beats shown
    app::fillTimeline(v, in);
    CHECK(v.retroShown && near(v.retroFrom, -4) && near(v.retroTo, -1));
    CHECK(v.switchCount == 1 && near(v.switches[0].at, -6) && v.switches[0].deck == 1);
    in.retro = {}; // none: a retro take would be refused
    app::fillTimeline(v, in);
    CHECK(! v.retroShown);
}

int main()
{
    retroAndSwitches();
    history();
    barsAndPast();
    clips();
    restarting();
    unheard();
    layoutBoxes();
    barCount();
    deckTouch();
    output();
    if (failures == 0)
        std::printf("timeline: all passed\n");
    return failures == 0 ? 0 : 1;
}
