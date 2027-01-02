// The timeline's contents: the master's bars around now, the input's loudness in the past, the takes as clips.
#include "app/Timeline.h"
#include "gui/screens/home/HomeLayout.h"
#include "gui/screens/home/StemsView.h"

#include <array>
#include <cmath>
#include <cstdio>
#include <memory>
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

constexpr int kSecond = engine::kWaveColumnsPerSecond;

base::WaveColumn column(int level)
{
    return {static_cast<std::uint8_t>(level), 0, 0, 0};
}

void history()
{
    app::WaveHistory h;
    CHECK(h.loudest(0, 10).level == 0);
    for (int i = 0; i < 10; ++i)
        h.push(column(i));
    CHECK(h.count() == 10 && h.loudest(9, 10).level == 9 && h.loudest(2, 5).level == 4);
    CHECK(h.loudest(-50, 1).level == 0 && h.loudest(10, 90).level == 0); // before the first, after the last
    for (int i = 0; i < app::WaveHistory::kColumns; ++i)
        h.push(column(1));
    CHECK(h.loudest(0, 10).level == 0 && h.loudest(10, 11).level == 1); // older than what is held
}

// As time passes the waveforms move by whole pixels, and a pixel's column stays as it is
void scrollsWhole()
{
    app::WaveHistory h;
    unsigned noise = 1;
    const auto next = [&]
    {
        noise = noise * 1103515245 + 12345;
        return column(static_cast<int>(noise >> 16 & 0xFF));
    };
    for (int i = 0; i < app::WaveHistory::kColumns / 2; ++i)
        h.push(next());
    prolink::TrackWave w;
    w.perSecond = 150;
    for (int i = 0; i < 150 * 60; ++i)
        w.columns.push_back(next());
    struct Zoom
    {
        int bars, widthPx;
    };
    const int start = static_cast<int>(gui::home::kStartWave.w); // the start page's narrower one
    for (const auto [bars, widthPx] :
         {Zoom{1, gui::home::kTimelineWidth}, Zoom{2, gui::home::kTimelineWidth}, Zoom{4, gui::home::kTimelineWidth},
          Zoom{gui::home::StartView::kBackBars, start}})
    {
        gui::home::TimelineView before, v;
        app::TimelineInput in;
        in.widthPx = widthPx;
        in.nowMs = 10000;
        in.master = {true, 10000, 1, 123.4};
        in.history = &h;
        in.backBars = in.aheadBars = bars;
        in.decks[0].number = 1;
        in.decks[0].clock = in.master;
        in.decks[0].wave = &w;
        in.decks[0].rate = 1.017;
        in.decks[0].positionMs = 20000;
        in.decks[0].playing = true;
        app::fillTimeline(before, in);
        int moves = 0, heard = 0;
        // Where the lines of beats 0 to 7 are, from now
        const auto lines = [](const gui::home::TimelineView& t)
        {
            std::array<int, 8> x{};
            const float perBeat = static_cast<float>(t.widthPx) / (t.backBeats + t.aheadBeats);
            for (std::size_t i = 0; i < x.size(); ++i)
                x[i] = static_cast<int>(std::floor(
                    (static_cast<float>(i) - 4 * static_cast<float>(t.bar) - t.phase) * perBeat + t.intoPx + 0.02f));
            return x;
        };
        for (int turn = 0; turn < 60; ++turn)
        {
            in.nowMs += 7.3;
            for (; heard * app::WaveHistory::kColumnMs < in.nowMs - 10000; ++heard)
                h.push(next());
            in.decks[0].positionMs += 7.3 * in.decks[0].rate;
            app::fillTimeline(v, in);
            const auto shifted = [&](const auto& was, const auto& is, int first, int last)
            {
                for (int by = 0; by < 8; ++by)
                {
                    bool same = true;
                    for (int px = first; px < last - by && same; ++px)
                        same = is[static_cast<std::size_t>(px)] == was[static_cast<std::size_t>(px + by)];
                    if (same)
                        return by;
                }
                return -1;
            };
            // The newest pixels are still filling, two columns of them up close: they are left out
            const int past = shifted(before.past, v.past, 0, v.nowPx - 4);
            const int track = shifted(before.lanes[0].wave, v.lanes[0].wave, 0, v.widthPx);
            CHECK(past >= 0 && track >= 0);
            // The bars' lines keep their distances, and step with the track
            const auto was = lines(before), is = lines(v);
            for (std::size_t i = 0; i < is.size(); ++i)
                CHECK(was[i] - is[i] == track);
            moves += past + track;
            before = v;
        }
        CHECK(moves > 0);
    }
}

void barsAndPast()
{
    app::WaveHistory h;
    for (int i = 0; i < 10 * kSecond; ++i)
        h.push(column(i == 9 * kSecond ? 200 : 20)); // loud one second ago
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
    CHECK(v.past[second - 1].level == 200 || v.past[second].level == 200);
    CHECK(v.past[200].level == 20 && v.past[340].level == 20 && v.past[359].level == 20);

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
    // It is in a 4-beat loop from beat 33, and half a second past beat 34. The next beat is not here yet after the end
    in.decks[2].loop = {34, 4, 33};
    app::fillTimeline(v, in);
    CHECK(near(v.lanes[1].loopFrom, -1 - 128.0f / 120) && near(v.lanes[1].loopTo, 3 - 128.0f / 120));
    CHECK(v.lanes[0].loopTo <= v.lanes[0].loopFrom);
    in.decks[2].loop = {36, 4, 33};
    app::fillTimeline(v, in);
    CHECK(near(v.lanes[1].loopFrom, 1 - 128.0f / 120));
    in.decks[2].loop.first = 0; // it does not say where
    app::fillTimeline(v, in);
    CHECK(v.lanes[1].loopTo <= v.lanes[1].loopFrom);
    in.decks[2].loop = {};
    // Its track: one second loud from 2 s, it is at 1.5 s. Half a second ahead is one beat at 120
    prolink::TrackWave w;
    w.perSecond = 150;
    w.columns.assign(150 * 4, {});
    for (int i = 300; i < 450; ++i)
        w.columns[static_cast<std::size_t>(i)].level = 255;
    in.decks[2].wave = &w;
    in.decks[2].positionMs = 1500;
    app::fillTimeline(v, in);
    {
        const auto& l = v.lanes[1];
        const float perBeat = static_cast<float>(gui::home::kTimelinePx) / 32;
        const auto at = [&](float beats)
        {
            const auto px = static_cast<std::size_t>(std::lround(static_cast<float>(v.nowPx) + beats * perBeat));
            return l.wave[px].loudness();
        };
        CHECK(l.hasWave && near(at(-0.5f), 0) && near(at(1.2f), 1) && near(at(2.8f), 1) && near(at(3.3f), 0));
        // At +6 % pitch, it comes sooner
        in.decks[2].rate = 1.06;
        app::fillTimeline(v, in);
        CHECK(near(at(0.97f), 1) && near(at(2.9f), 0));
        in.decks[2].rate = 1;
    }
    // Only C, the sampling page and the start screen draw waveforms along the timeline, so only they get any
    {
        using gui::home::Frame;
        auto one = in;
        one.decks[0].wave = &w;
        one.decks[0].positionMs = 1500;
        const auto made = [&](Frame frame)
        {
            one.frame = frame;
            app::fillTimeline(v, one);
            return std::array{v.lanes[0].hasWave, v.lanes[1].hasWave, v.past[200].level == 20};
        };
        CHECK((made(Frame::Grid) == std::array{true, true, true}));
        CHECK((made(Frame::Sequence) == std::array{false, false, false}));
        CHECK((made(Frame::Capture) == std::array{true, true, true}));
        CHECK((made(Frame::Start) == std::array{true, true, true}));
        CHECK((made(Frame::Arranger) == std::array{false, false, false}));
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

// A take nobody hears stands still at its top. One that waits to start begins on its bar.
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
    CHECK(v.clipCount == 0); // neither heard nor selected
    takes.selected = 0;
    app::fillTimeline(v, in);
    CHECK(v.clipCount == 1 && v.clips[0].silent && near(v.clips[0].roundStart, 0));
    c.startWait = true;
    c.launchBeats = 3;
    app::fillTimeline(v, in);
    CHECK(! gui::home::showsPlace(c));
    CHECK(v.clipCount == 1 && ! v.clips[0].silent && near(v.clips[0].from, 3) && near(v.clips[0].roundStart, 3));
    c.startWait = false;
    c.launchBeats = -1;
    c.onMain = true;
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
    auto& cued = takes.cells[1]; // pad 2: starts in 2 beats
    cued.state = TakeCell::State::Playing;
    cued.startWait = true;
    cued.beats = 8;
    cued.launchBeats = 2;
    auto& rec = takes.cells[9]; // pad 10: recording, half of 4 beats
    rec.state = TakeCell::State::Recording;
    rec.beats = 4;
    rec.progress = 0.5f;
    auto& more = takes.cells[12]; // pad 13: on MAIN, on the last row
    more.state = TakeCell::State::Playing;
    more.onMain = true;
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
    // Ten takes that matter: eight rows, the selected one and those recording first, the rest counted
    for (auto& cell : takes.cells)
        if (cell.state == TakeCell::State::Empty)
        {
            cell.state = TakeCell::State::Playing;
            cell.beats = 4;
            cell.onMain = true;
        }
    for (int i = 0; i < 16; ++i) // heard: pads 3 to 7 and 13, and pad 2 waits to start
        takes.cells[static_cast<std::size_t>(i)].onMain = (i >= 2 && i <= 6) || i == 12;
    takes.cells[15].next = TakeCell::State::Armed; // pad 16 recorded again, not heard
    const int selected = takes.selected;
    takes.selected = 7;
    app::fillTimeline(v, in);
    CHECK(v.rowCount == gui::home::kShownRows && v.hiddenTakes == 2);
    CHECK(v.clipCount <= gui::home::TimelineView::kMaxClips);
    bool seen[16]{};
    int lastRowPad[gui::home::kShownRows]{};
    for (int k = 0; k < v.clipCount; ++k)
    {
        const auto& c = v.clips[static_cast<std::size_t>(k)];
        seen[c.pad - 1] = true;
        lastRowPad[c.row] = c.pad;
    }
    CHECK(seen[7] && seen[9] && seen[15] && seen[1] && seen[4] && ! seen[12]); // selected, recording, heard
    takes.cells[15].next = TakeCell::State::Empty;
    for (int r = 1; r < gui::home::kShownRows; ++r)
        CHECK(lastRowPad[r] > lastRowPad[r - 1]); // still in pad order
    takes.selected = selected;
    for (auto& cell : takes.cells) // all heard again
        cell.onMain = true;

    // Paused, all are silent. Playing, a stopped take is
    in.transport.state = gui::home::TransportView::State::Paused;
    app::fillTimeline(v, in);
    for (int k = 0; k < v.clipCount; ++k)
    {
        const auto& c = v.clips[static_cast<std::size_t>(k)];
        if (c.kind == Clip::Kind::Plays)
            CHECK(c.silent);
    }
    takes.cells[12].onMain = false;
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
    app::WaveHistory main;
    for (int i = 0; i < kSecond; ++i) // a loud second, then half a second of silence
        main.push(column(200));
    for (int i = 0; i < kSecond / 2; ++i)
        main.push({});
    gui::home::TimelineView v;
    app::TimelineInput in;
    in.nowMs = 10000;
    in.master = {true, 10000, 1, 120};
    in.output = &main;
    app::fillTimeline(v, in);
    const float perBeat = static_cast<float>(gui::home::kTimelinePx) / 32;
    const auto at = [&](float beats)
    { return v.output[static_cast<std::size_t>(std::lround(static_cast<float>(v.nowPx) - beats * perBeat))].level; };
    CHECK(at(0.5f) == 0 && at(2) == 200 && at(3.5f) == 0 && v.past[static_cast<std::size_t>(v.nowPx - 30)].level == 0);
}

// A touch on a deck's tile in A and SAMPLING, on its lane in C
void deckTouch()
{
    using gui::home::deckAt;
    using gui::home::Frame;
    // A touch selects a take: its row in A, its pad in B and SAMPLING
    {
        const auto view = std::make_unique<gui::home::HomeView>();
        const auto takeAt = [&](gui::home::Layout layout, float x, float y)
        {
            view->layout = layout;
            return gui::home::takeAt(*view, static_cast<int>(x), static_cast<int>(y));
        };
        using gui::home::Layout;
        view->sequence.rowCount = 2;
        view->sequence.rows[0].pad = 2;
        view->sequence.rows[1].pad = 8;
        const auto second = gui::home::sequenceRowBox(2, 1);
        CHECK(takeAt(Layout::Sequence, 200, second.y + 2) == 8);
        CHECK(takeAt(Layout::Sequence, 20, gui::home::sequenceRowBox(2, 0).y + 2) == 2); // its name too
        CHECK(takeAt(Layout::Sequence, 200, 125) == -1);                                 // the bars' numbers
        const auto last = gui::home::sequenceRowBox(gui::home::kShownRows, gui::home::kShownRows - 1);
        CHECK(last.y + last.h <= gui::home::kContentBottom);
        const auto pad1 = gui::home::bigPadBox(gui::home::kBigPadsBox, 0);
        CHECK(pad1.y > gui::home::bigPadBox(gui::home::kBigPadsBox, 12).y); // pad 1 at the bottom
        CHECK(takeAt(Layout::Pads, pad1.x + 5, pad1.y + 5) == 0);
        const auto third = gui::home::pastPadBox(2);
        view->sampling = true;
        CHECK(takeAt(Layout::Sequence, third.x + 3, third.y + 3) == 2);
        CHECK(takeAt(Layout::Sequence, 200, second.y + 2) == -1);
        const auto last16 = gui::home::pastPadBox(15);
        CHECK(last16.x + last16.w <= gui::home::kScreenRight && last16.y < third.y);
    }
    // SAMPLING: a touch on the waveform is a place in the input's own beats
    {
        using gui::home::captureBeatAt;
        const auto view = std::make_unique<gui::home::HomeView>();
        view->timeline.backBeats = view->timeline.aheadBeats = 24;
        CHECK(near(captureBeatAt(*view, 400), 0) && near(captureBeatAt(*view, 10), -24));
        view->capture.beatScale = 0.5f;
        CHECK(near(captureBeatAt(*view, 205), -24));
    }
    // The stem page: its pads lie at the right of the rows, and take their place once a stem is chosen
    {
        gui::home::TakeStems plays;
        plays.state = gui::home::TakeStems::State::Split;
        plays.on = {false, true, false, true};
        CHECK(plays.instead(0) == -1); // off MAIN
        plays.main = true;
        CHECK(plays.instead(0) == 1 && plays.instead(1) == -1 && plays.instead(2) == 1);
        plays.on = {};
        CHECK(plays.instead(0) == -1); // on MAIN, and silent
        using gui::home::stemPadAt, gui::home::stemTypeAt;
        const auto row = gui::home::stemRowBox(2);
        const int x = static_cast<int>(row.x + 40), y = static_cast<int>(row.y + 40);
        CHECK(stemPadAt(-1, x, y) == -1 && stemPadAt(2, x, y) == 4);
        CHECK(stemTypeAt(x, y) == -1 && stemTypeAt(20, y) == 2);
        for (const int chosen : {-1, 0})
        {
            const auto last = gui::home::stemPadBox(chosen, 3);
            CHECK(last.x + last.w <= gui::home::kScreenRight && last.y + last.h <= gui::home::kContentBottom);
            CHECK(stemPadAt(chosen, static_cast<int>(last.x + 5), static_cast<int>(last.y + 5)) == 3);
        }
    }
    // Lengths in beats, the number alone
    CHECK(gui::home::beatsText(0.25f) == "1/4" && gui::home::beatsText(0.5f) == "1/2" &&
          gui::home::beatsText(1) == "1" && gui::home::beatsText(32) == "32" && gui::home::beatsText(0.75f) == "3/4" &&
          gui::home::beatsText(1.5f) == "1 1/2" && gui::home::beatsText(2.0625f) == "2 1/16");
    // The IN meter switches the input monitor where it shows, and OUT, beside it, does not
    {
        const Frame l = Frame::Grid;
        const auto in = gui::home::meterBox(0), out = gui::home::meterBox(1);
        const int x = static_cast<int>(in.x + in.w / 2), y = static_cast<int>(in.y + in.h / 2);
        CHECK(gui::home::inMeterAt(l, x, y));
        CHECK(! gui::home::inMeterAt(l, static_cast<int>(out.x + out.w / 2), y));
        CHECK(! gui::home::inMeterAt(l, x, 60));
        CHECK(out.x >= in.x + gui::home::kMeterW);
        CHECK(! gui::home::inMeterAt(Frame::Loop, x, y));
    }
    gui::home::TimelineView t;
    const auto mid = [](int i)
    {
        const auto b = gui::home::tileBox(i);
        return std::pair{static_cast<int>(b.x + b.w / 2), static_cast<int>(b.y + b.h / 2)};
    };
    CHECK(deckAt(Frame::Sequence, t, false, mid(0).first, mid(0).second) == 1);
    CHECK(deckAt(Frame::Sequence, t, false, mid(2).first, mid(2).second) == 3);
    CHECK(deckAt(Frame::Pads, t, false, mid(2).first, mid(2).second) == 0); // the pads take its place
    const auto key = gui::home::snapshotBox(15);
    const int keyX = static_cast<int>(key.x + 2), keyY = static_cast<int>(key.y + 2);
    CHECK(gui::home::snapshotAt(Frame::Pads, keyX, keyY) == 15 && key.x + key.w <= gui::home::kScreenRight);
    CHECK(gui::home::snapshotAt(Frame::Sequence, keyX, keyY) == -1);
    using gui::home::StartCard;
    CHECK(gui::home::startCardAt(Frame::Start, 100, 300) == StartCard::Sampling);
    CHECK(gui::home::startCardAt(Frame::Start, 600, 380) == StartCard::Sessions);
    CHECK(gui::home::startCardAt(Frame::Start, 100, 440) == StartCard::View);
    CHECK(gui::home::startCardAt(Frame::Start, 700, 440) == StartCard::Controls);
    CHECK(gui::home::startSessionAt(Frame::Start, 600, 150) == 0 &&
          gui::home::startSessionAt(Frame::Start, 600, 320) == 3);
    CHECK(gui::home::startSessionAt(Frame::Start, 100, 150) == -1 &&
          gui::home::startSessionAt(Frame::Pads, 600, 150) == -1);
    CHECK(! gui::home::startCardAt(Frame::Start, 600, 200) && ! gui::home::startCardAt(Frame::Pads, 100, 300));
    CHECK(deckAt(Frame::Sequence, t, false, mid(4).first, mid(4).second) == 0); // Rephrase's own tile
    CHECK(deckAt(Frame::Sequence, t, false, mid(0).first, 200) == 0);
    t.laneCount = 2;
    t.lanes[0].number = 2;
    t.lanes[1].number = 4;
    CHECK(deckAt(Frame::Capture, t, false, mid(1).first, mid(1).second) == 2); // SAMPLING has the tiles too
    CHECK(deckAt(Frame::Capture, t, false, mid(1).first, 200) == 0);
    t.lanes[0].live = t.lanes[0].playing = t.lanes[1].live = t.lanes[1].playing = true;
    const auto lanes = gui::home::gridBoxes(t, false).lanes;
    CHECK(deckAt(Frame::Grid, t, false, 300, static_cast<int>(lanes[1].y + 5)) == 4);
    CHECK(deckAt(Frame::Grid, t, false, 300, static_cast<int>(lanes[0].y + 5)) == 2);
}

// The bars are counted as now passes them, so a bar keeps its shade as it scrolls by
// C: a tall lane for each deck that is heard, a thin one for a deck that cues, and a line for each take that is heard
void grid()
{
    using gui::home::Frame;
    auto view = std::make_unique<gui::home::TimelineView>();
    auto& v = *view;
    gui::home::TakesView takes;
    app::TimelineInput in;
    in.nowMs = 10000;
    in.frame = Frame::Grid;
    in.widthPx = gui::home::kTimelineWidth;
    in.master = {true, 9900, 2, 125};
    in.takes = &takes;
    for (int i = 0; i < 3; ++i)
    {
        auto& d = in.decks[static_cast<std::size_t>(i)];
        d.number = i + 1;
        d.clock = in.master;
        d.playing = i < 2;
    }
    for (const int pad : {1, 4, 6})
    {
        auto& c = takes.cells[static_cast<std::size_t>(pad)];
        c.state = TakeCell::State::Playing;
        c.beats = 4;
        c.onMain = pad == 4;
    }
    takes.selected = 6;

    // No mixer says what is on air: both decks that play are heard
    app::fillTimeline(v, in);
    CHECK(v.lanes[0].live && v.lanes[1].live && ! v.lanes[2].live);
    CHECK(v.rowCount == 2 && v.hiddenTakes == 0); // pad 5 on MAIN and the selected one, not pad 2

    in.decks[1].onAir = true;
    app::fillTimeline(v, in);
    CHECK(! v.lanes[0].live && v.lanes[1].live);
    const auto g = gui::home::gridBoxes(v, false);
    CHECK(g.lanes[1].y < g.lanes[0].y && g.lanes[1].h > g.lanes[0].h && near(g.lanes[2].h, 0));
    CHECK(g.takes.y >= g.lanes[0].y + g.lanes[0].h && g.takes.y + g.takes.h <= g.main.y);
    const auto at = [&](const gui::home::Box& b) { return static_cast<int>(b.y + b.h / 2); };
    CHECK(gui::home::deckAt(Frame::Grid, v, false, 300, at(g.lanes[1])) == 2);
    CHECK(gui::home::deckAt(Frame::Grid, v, false, 300, at(g.lanes[0])) == 1);
    CHECK(gui::home::deckAt(Frame::Grid, v, false, 300, at(g.main)) == 0);
    const auto home = std::make_unique<gui::home::HomeView>();
    home->layout = gui::home::Layout::Grid;
    home->timeline = v;
    CHECK(gui::home::takeAt(*home, 300, static_cast<int>(g.takes.y + 2)) == 4);
    CHECK(gui::home::takeAt(*home, 300, at(g.main)) == -1);

    // Every pad heard and four decks: it all fits
    for (auto& c : takes.cells)
    {
        c.state = TakeCell::State::Playing;
        c.beats = 4;
        c.onMain = true;
    }
    in.decks[3] = in.decks[1];
    in.decks[3].number = 4;
    in.decks[2].playing = in.decks[2].onAir = in.decks[0].onAir = true;
    app::fillTimeline(v, in);
    const auto full = gui::home::gridBoxes(v, false);
    CHECK(v.rowCount == gui::home::kShownRows && full.lanes[3].h > 20);
    CHECK(full.takes.y + full.takes.h <= full.main.y);
    const auto line = gui::home::gridBoxes(v, true); // and LINE IN with them
    CHECK(line.lineIn.h > 20 && line.lanes[0].y >= line.lineIn.y + line.lineIn.h && line.lanes[3].h > 20);
    CHECK(line.takes.y + line.takes.h <= line.main.y);
}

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
    scrollsWhole();
    barsAndPast();
    clips();
    restarting();
    unheard();
    layoutBoxes();
    barCount();
    deckTouch();
    grid();
    output();
    if (failures == 0)
        std::printf("timeline: all passed\n");
    return failures == 0 ? 0 : 1;
}
