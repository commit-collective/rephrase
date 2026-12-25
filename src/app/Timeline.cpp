#include "app/Timeline.h"

#include <algorithm>
#include <cmath>

namespace app
{
void PeakHistory::push(float peak) noexcept
{
    columns_[static_cast<std::size_t>(next_)] = peak;
    next_ = (next_ + 1) % kColumns;
    held_ = std::min(held_ + 1, kColumns);
}

float PeakHistory::loudest(int newer, int older) const noexcept
{
    newer = std::max(newer, 0);
    older = std::min(older, held_ - 1);
    float m = 0;
    for (int ago = newer; ago <= older; ++ago)
        m = std::max(m, columns_[static_cast<std::size_t>((next_ - 1 - ago + 2 * kColumns) % kColumns)]);
    return m;
}

namespace
{
using gui::home::TakeCell;
using gui::home::TimelineView;
using Clip = TimelineView::Clip;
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
        l.bar = count(static_cast<std::size_t>(std::clamp(d.number, 1, 4)), l.phase);
        l.master = d.master;
        l.input = d.input;
        l.playing = d.playing;
        l.onAir = d.onAir;
        l.tempo = d.clock.bpm;
        l.beatScale = l.beats ? static_cast<float>(bpm / d.clock.bpm) : 1.0f;
        l.model = d.model;
        // Its track, each pixel the loudest of what it plays there: now at its position, time at its pitch
        l.hasWave = d.wave != nullptr && d.positionMs >= 0 && d.rate > 0;
        if (! l.hasWave)
            continue;
        const double msPerPx = beatMs / perBeat * d.rate;
        for (int px = 0; px < v.widthPx; ++px)
        {
            const double from = d.positionMs + (px - v.nowPx) * msPerPx;
            l.wave[static_cast<std::size_t>(px)] = prolink::heightBetween(*d.wave, from, from + msPerPx);
        }
    }

    // The past, LINE IN's and MAIN's: each pixel the loudest of the columns it covers.
    v.nowPx = std::min(v.nowPx, v.widthPx);
    const auto fillPast = [&](const PeakHistory* h, std::array<float, gui::home::kTimelinePx>& out)
    {
        out.fill(0);
        if (h != nullptr)
            for (int px = 0; px < v.nowPx; ++px)
            {
                const double olderMs = (v.nowPx - px) / perBeat * beatMs,
                             newerMs = (v.nowPx - px - 1) / perBeat * beatMs;
                const auto newer = static_cast<int>(std::floor(newerMs / PeakHistory::kColumnMs));
                const auto older = std::max(newer, static_cast<int>(std::ceil(olderMs / PeakHistory::kColumnMs)) - 1);
                out[static_cast<std::size_t>(px)] = h->loudest(newer, older);
            }
    };
    fillPast(in.history, v.past);
    fillPast(in.output, v.output);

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
        if (c.state == TakeCell::State::Playing && (c.onMain || c.inPhones))
            return 2;
        return c.state == TakeCell::State::Playing ? 3 : 4;
    };
    std::vector<int> shown; // pads
    for (int pad = 0; pad < kPadsPerPage; ++pad)
        if (const int slot = in.page.slotOf(pad);
            slot >= 0 && in.takes->cells[static_cast<std::size_t>(slot)].state != TakeCell::State::Empty)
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
            // Heard nowhere: stopped and out of the headphones, or on MAIN while paused
            p.silent = c.onMain ? paused : ! c.inPhones && ! c.startWait && ! c.cueWait;
            // One nobody hears stands still at its top
            p.roundStart = c.launchBeats >= 0       ? c.launchBeats
                           : c.cueWait              ? std::max(c.cueBeats, 0.0f)
                           : c.onMain || ! p.silent ? -c.progress * round
                                                    : 0;
            p.from = std::max(p.roundStart, 0.0f);
            p.to = v.aheadBeats;
            add(p);
            break;
        }
        }
    }
}
} // namespace app
