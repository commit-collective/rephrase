#include "app/Timeline.h"

#include <algorithm>
#include <cmath>
#include <span>

namespace app
{
void WaveHistory::push(const base::WaveColumn& c) noexcept
{
    columns_[static_cast<std::size_t>(count_++ % kColumns)] = c;
}

base::WaveColumn WaveHistory::loudest(std::int64_t from, std::int64_t to) const noexcept
{
    from = std::max({from, count_ - kColumns, std::int64_t{0}});
    to = std::min(to, count_);
    base::WaveColumn most;
    for (auto i = from; i < to; ++i)
        most.add(columns_[static_cast<std::size_t>(i % kColumns)]);
    return most;
}

namespace
{
using gui::home::TakeCell;
using gui::home::TimelineView;
using Clip = TimelineView::Clip;

// A scrolling waveform's pixels. The columns are grouped from the audio's start, `perPx` to a group, and a group is a
// pixel: it holds the same columns wherever it is drawn, so the waveform moves by whole pixels and never shimmers.
// `nowGroup` is the group at `nowPx`. `loudest` gives the loudest of the columns from one up to another.
template <class Loudest>
void fillWave(std::span<base::WaveColumn> out, int nowPx, std::int64_t nowGroup, double perPx, const Loudest& loudest)
{
    const auto first = nowGroup - nowPx;
    if (perPx >= 1) // each group is read once, for its own pixel and the two beside it
    {
        const auto read = [&](std::int64_t group)
        {
            return loudest(base::columnAt(static_cast<double>(group) * perPx),
                           base::columnAt(static_cast<double>(group + 1) * perPx));
        };
        base::WaveColumn before = read(first - 1), own = read(first);
        for (std::size_t px = 0; px < out.size(); ++px)
        {
            const base::WaveColumn after = read(first + static_cast<std::int64_t>(px) + 1);
            out[px] = base::smoothed(before, own, after);
            before = own;
            own = after;
        }
        return;
    }
    for (std::size_t px = 0; px < out.size(); ++px)
    {
        const auto group = static_cast<double>(first + static_cast<std::int64_t>(px));
        out[px] = base::smoothColumn(group * perPx, (group + 1) * perPx, loudest);
    }
}

// How far, in pixels, a place may stray from where it is drawn before it is drawn anew
constexpr double kSlack = 0.6;

// The pixel that `at` is on, one that moves with `steady`: `held` pixels from it, and it steps when `steady` does.
std::int64_t steadyPixel(double at, double steady, std::int64_t& held, double slack = kSlack)
{
    if (std::fabs(at - steady - static_cast<double>(held)) > slack)
        held = std::llround(at - steady);
    return static_cast<std::int64_t>(std::floor(steady)) + held;
}
} // namespace

void fillTimeline(TimelineView& v, const TimelineInput& in)
{
    const bool beats = in.master.valid && in.master.bpm > 0 && in.master.barBeat >= 1;
    const double bpm = beats ? in.master.bpm : in.clockBpm;
    const double beatMs = 60000.0 / bpm;
    v.beats = beats;
    v.backBeats = static_cast<float>(4 * std::max(in.backBars, 1));
    v.aheadBeats = static_cast<float>(4 * std::max(in.aheadBars, 1));
    v.widthPx = std::clamp(in.widthPx, 16, gui::home::kTimelinePx);
    const double span = v.backBeats + v.aheadBeats, perBeat = v.widthPx / span;
    v.nowPx = static_cast<int>(std::lround(static_cast<double>(v.backBeats) * perBeat));
    // The pixels gone by on a steady clock. All that scrolls steps to the next pixel when it does, so the bars, the
    // waveforms and the clips move as one.
    const double steady = in.nowMs / beatMs * perBeat, step = std::floor(steady);
    // How far now is into its pixel, for bars whose bar and phase are these, `beatPx` to a beat
    const auto intoPixel = [&](std::size_t i, std::int64_t bar, float phase, double beatPx)
    {
        const double at = (4 * static_cast<double>(bar) + static_cast<double>(phase)) * beatPx;
        double& held = v.gridHeld[i];
        if (std::fabs(steady - at - held) > kSlack)
            held = steady - at;
        return static_cast<float>(at + held - step);
    };
    // Where now is in a bar, from a deck's last beat, at its own tempo
    const auto phaseOf = [&](const MasterClock& c)
    {
        const double since = std::max(0.0, (in.nowMs - c.beatMs) * c.bpm / 60000.0);
        return static_cast<float>(std::fmod(c.barBeat - 1 + since, 4.0));
    };
    // A bar counted each time the phase wraps round: forward past 4, or back when the deck goes back
    const auto count = [&](std::size_t i, float phase)
    {
        const float last = v.lastPhase[i];
        if (phase < last - 2)
            ++v.barCount[i];
        else if (phase > last + 2)
            --v.barCount[i];
        v.lastPhase[i] = phase;
        return v.barCount[i];
    };
    v.phase = beats ? phaseOf(in.master) : 0.0f;
    v.bar = count(0, v.phase);
    v.intoPx = intoPixel(0, v.bar, v.phase, perBeat);
    // The waveforms that the frame draws: every deck's on B and D, the input's own on A and C too
    using gui::home::Frame;
    const bool waves = in.frame != Frame::Arranger, grid = in.frame == Frame::Grid;
    const bool allDecks = grid || in.frame == Frame::Capture;
    // Without a mixer that says what is on air, a deck that plays is taken as heard
    const bool airKnown =
        std::any_of(in.decks.begin(), in.decks.end(), [](const auto& d) { return d.number != 0 && d.onAir; });
    v.laneCount = 0;
    for (const auto& d : in.decks)
    {
        if (d.number == 0)
            continue;
        auto& l = v.lanes[static_cast<std::size_t>(v.laneCount++)];
        l = {};
        l.number = d.number;
        l.beats = d.clock.valid && d.clock.bpm > 0 && d.clock.barBeat >= 1;
        l.phase = l.beats ? phaseOf(d.clock) : 0.0f;
        const auto deck = static_cast<std::size_t>(std::clamp(d.number, 1, 4));
        l.bar = count(deck, l.phase);
        l.master = d.master;
        l.input = d.input;
        l.playing = d.playing;
        l.onAir = d.onAir;
        l.live = d.playing && (d.onAir || ! airKnown);
        l.tempo = d.clock.bpm;
        l.beatScale = l.beats ? static_cast<float>(bpm / d.clock.bpm) : 1.0f;
        l.intoPx = intoPixel(deck, l.bar, l.phase, perBeat * static_cast<double>(l.beatScale));
        l.model = d.model;
        // Its track: now at its position, time at its pitch
        l.hasWave = waves && (d.input || allDecks) && d.wave != nullptr && d.wave->perSecond > 0 && d.positionMs >= 0 &&
                    d.rate > 0;
        if (! l.hasWave)
            continue;
        const double perMs = d.wave->perSecond / 1000;
        const double perPx = beatMs / perBeat * d.rate * perMs, at = d.positionMs * perMs / perPx;
        // A deck that stands still has no part in the scrolling
        const std::int64_t nowGroup =
            d.playing ? steadyPixel(at, steady, v.waveHeld[deck]) : static_cast<std::int64_t>(std::floor(at));
        fillWave(std::span(l.wave).first(static_cast<std::size_t>(v.widthPx)), v.nowPx, nowGroup, perPx,
                 [&](std::int64_t from, std::int64_t to) { return base::loudest(d.wave->columns, from, to); });
    }

    // The past, LINE IN's and MAIN's
    v.nowPx = std::min(v.nowPx, v.widthPx);
    const auto fillPast =
        [&](const WaveHistory* h, std::int64_t& held, std::array<base::WaveColumn, gui::home::kTimelinePx>& out)
    {
        out.fill({});
        if (h == nullptr || ! waves)
            return;
        constexpr double kLate = 2; // columns: they come a few at a time
        const double perPx = beatMs / perBeat / WaveHistory::kColumnMs;
        fillWave(std::span(out).first(static_cast<std::size_t>(v.nowPx)), v.nowPx,
                 steadyPixel(static_cast<double>(h->count()) / perPx, steady, held, kSlack + kLate / perPx), perPx,
                 [&](std::int64_t from, std::int64_t to) { return h->loudest(from, to); });
    };
    fillPast(in.history, v.pastHeld, v.past);
    fillPast(in.output, v.outputHeld, v.output);

    // The retro range and the input's switches, on the input's lane
    {
        const auto beatsAgo = [&](double ms) { return static_cast<float>((ms - in.nowMs) / beatMs); };
        v.retroShown = in.retro.startMs >= 0 && in.retro.endMs >= in.retro.startMs;
        if (v.retroShown)
        {
            v.retroFrom = std::max(beatsAgo(in.retro.startMs), -v.backBeats);
            v.retroTo = std::min(beatsAgo(in.retro.endMs), 0.0f);
            v.retroShown = v.retroTo > v.retroFrom;
        }
        v.switchCount = 0;
        for (const auto& s : in.switches)
            if (s.ms >= 0 && s.deck > 0 && beatsAgo(s.ms) >= -v.backBeats && beatsAgo(s.ms) <= 0)
                v.switches[static_cast<std::size_t>(v.switchCount++)] = {beatsAgo(s.ms), s.deck};
    }
    // The clips, a row for each pad with a take, pad 1 at the top as on the pads. When more takes than rows have
    // one, the rows go to the selected take, then those recording or armed, then those heard, then the others.
    v.clipCount = 0;
    v.rowCount = 0;
    v.hiddenTakes = 0;
    if (in.takes == nullptr)
        return;
    const auto rank = [&](int slot)
    {
        const auto& c = in.takes->cells[static_cast<std::size_t>(slot)];
        if (slot == in.takes->selected)
            return 0;
        const auto recording = [](TakeCell::State st)
        { return st == TakeCell::State::Recording || st == TakeCell::State::Armed; };
        if (recording(c.state) || (c.state == TakeCell::State::Playing && recording(c.next))) // or recorded again
            return 1;
        if (c.state == TakeCell::State::Playing && c.onMain)
            return 2;
        return c.state == TakeCell::State::Playing ? 3 : 4;
    };
    // D is for what is heard, or about to be, and the selected take
    const auto matters = [&](int slot)
    {
        const auto& c = in.takes->cells[static_cast<std::size_t>(slot)];
        return ! grid || rank(slot) < 3 || c.startWait || c.launchBeats >= 0;
    };
    std::vector<int> shown; // pads
    for (int pad = 0; pad < kPadsPerPage; ++pad)
        if (const int slot = in.page.slotOf(pad);
            slot >= 0 && in.takes->cells[static_cast<std::size_t>(slot)].state != TakeCell::State::Empty &&
            matters(slot))
            shown.push_back(pad);
    if (shown.size() > static_cast<std::size_t>(gui::home::kShownRows))
    {
        std::stable_sort(shown.begin(), shown.end(),
                         [&](int a, int b) { return rank(in.page.slotOf(a)) < rank(in.page.slotOf(b)); });
        v.hiddenTakes = static_cast<int>(shown.size()) - gui::home::kShownRows;
        shown.resize(gui::home::kShownRows);
        std::sort(shown.begin(), shown.end());
    }
    v.rowCount = static_cast<int>(shown.size());

    const auto toBeats = [&](double ms) { return static_cast<float>((ms - in.nowMs) / beatMs); };
    const auto add = [&](Clip c)
    {
        c.from = std::max(c.from, -v.backBeats);
        c.to = std::min(c.to, v.aheadBeats);
        if (c.to > c.from && v.clipCount < TimelineView::kMaxClips)
            v.clips[static_cast<std::size_t>(v.clipCount++)] = c;
    };
    using K = Clip::Kind;
    for (std::size_t row = 0; row < shown.size(); ++row)
    {
        const int pad = shown[row], slot = in.page.slotOf(pad);
        const auto& c = in.takes->cells[static_cast<std::size_t>(slot)];
        const auto& cut = in.cuts[static_cast<std::size_t>(slot)];
        Clip base;
        base.pad = pad + 1;
        base.row = static_cast<int>(row);
        base.onMain = c.onMain;
        const float length = static_cast<float>(c.beats > 0 ? c.beats : in.takes->lengthBeats);
        switch (c.state)
        {
        case TakeCell::State::Empty:
            break;
        case TakeCell::State::Armed:
        {
            Clip a = base;
            a.kind = K::Coming;
            a.from = c.waitBeats;
            a.to = c.waitBeats + length;
            add(a);
            break;
        }
        case TakeCell::State::Recording:
        {
            Clip r = base;
            r.kind = K::Recording;
            r.from = cut.startMs >= 0 ? toBeats(cut.startMs) : -c.progress * length;
            r.to = 0;
            add(r);
            Clip rest = base;
            rest.kind = K::Coming;
            rest.from = 0;
            rest.to = (1 - c.progress) * length;
            add(rest);
            break;
        }
        case TakeCell::State::Playing:
        {
            if (cut.startMs >= 0 && cut.endMs >= 0)
            {
                Clip k = base;
                k.kind = K::Cut;
                k.from = toBeats(cut.startMs);
                k.to = toBeats(cut.endMs);
                add(k);
            }
            // Its rounds, one clip for them all: from its launch when it waits for one, else from now
            Clip p = base;
            p.kind = K::Plays;
            const bool paused = in.transport.state == gui::home::TransportView::State::Paused;
            const float round = c.roundBeats > 0 ? c.roundBeats : length; // LENGTH may have shortened it
            p.roundBeats = round;
            if (c.onMain && c.launchBeats > 0) // it plays on until it starts again
            {
                Clip until = p;
                until.roundStart = -c.progress * round;
                until.to = std::min(c.launchBeats, v.aheadBeats);
                until.silent = paused;
                add(until);
            }
            // Not heard: stopped, or paused
            p.silent = c.onMain ? paused : ! c.startWait;
            // One nobody hears stands still at its top
            p.roundStart = c.launchBeats >= 0 ? c.launchBeats : c.onMain || ! p.silent ? -c.progress * round : 0;
            p.from = std::max(p.roundStart, 0.0f);
            if (grid && c.onMain && c.launchBeats < 0) // and the rounds MAIN has heard of it
                p.from = -(4 * static_cast<float>(c.heardBars) + v.phase);
            p.to = v.aheadBeats;
            add(p);
            break;
        }
        }
    }
}
} // namespace app
