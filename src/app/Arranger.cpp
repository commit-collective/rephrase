#include "app/Arranger.h"

#include "gui/screens/home/HomeView.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace app
{
namespace
{
constexpr double kBar = 4;
// A launch is seen a little after the beat it fell on, a take cut again later still, once it is copied
constexpr double kSeenLate = 0.2;
constexpr double kKnobGrid = 0.125; // the beats between two changes of a pad's knobs

bool sameTake(const PadTake& a, const PadTake& b) noexcept
{
    return a.asset == b.asset && a.id == b.id;
}

// A take's place in `takes`, added when it is not there
int placeOf(std::vector<PadTake>& takes, const PadTake& t)
{
    const auto at = std::find_if(takes.begin(), takes.end(), [&](const PadTake& o) { return sameTake(o, t); });
    const auto place = static_cast<int>(at - takes.begin());
    if (at == takes.end())
        takes.push_back(t);
    return place;
}
} // namespace

PadTake Arrangement::padOf(const Event& e) const
{
    PadTake t = takes.at(static_cast<std::size_t>(e.take));
    t.controls = e.controls;
    t.countBeats = e.countBeats;
    return t;
}

void Arrangement::tidy()
{
    std::erase_if(events, [this](const Event& e) { return e.beat >= beats; });
    std::stable_sort(events.begin(), events.end(), [](const Event& a, const Event& b) { return a.beat < b.beat; });
    std::array<bool, engine::kTakes> heard{};
    for (const auto& e : events)
        heard.at(static_cast<std::size_t>(e.pad)) |= e.on;

    std::vector<Event> out;
    std::array<const Event*, engine::kTakes> first{};
    for (const auto& e : events)
        if (const auto i = static_cast<std::size_t>(e.pad); heard[i] && first[i] == nullptr)
        {
            first[i] = &e;
            Event off = e;
            off.beat = 0;
            off.on = off.restart = false;
            if (e.beat > 0)
                out.push_back(off);
        }
    std::array<int, engine::kTakes> last{}; // the place in `out` of a pad's last event, from 1
    for (std::size_t k = 0; k < out.size(); ++k)
        last[static_cast<std::size_t>(out[k].pad)] = static_cast<int>(k) + 1;
    for (const auto& e : events)
    {
        const auto i = static_cast<std::size_t>(e.pad);
        if (! heard[i])
            continue;
        if (last[i] > 0 && out[static_cast<std::size_t>(last[i] - 1)].beat == e.beat)
            out[static_cast<std::size_t>(last[i] - 1)] = e;
        else
        {
            out.push_back(e);
            last[i] = static_cast<int>(out.size());
        }
    }
    std::vector<PadTake> used;
    std::array<int, engine::kTakes> was{}; // the place in `events` of a pad's last one, from 1
    events.clear();
    for (auto& e : out)
    {
        e.take = placeOf(used, takes.at(static_cast<std::size_t>(e.take)));
        auto& place = was[static_cast<std::size_t>(e.pad)];
        const Event* before = place > 0 ? &events[static_cast<std::size_t>(place - 1)] : nullptr;
        e.launch = before == nullptr || before->take != e.take || before->on != e.on || e.restart;
        if (! e.launch && before->controls == e.controls && before->countBeats == e.countBeats) // it changes nothing
            continue;
        events.push_back(e);
        place = static_cast<int>(events.size());
    }
    takes = std::move(used);
}

void Arranger::restart(double start)
{
    start_ = launchStart_ = start;
    waiting_ = {};
    sentFor_.fill(-1);
}

void Arranger::play(double now)
{
    playing_ = true;
    restart(std::ceil((now + kLaunchLeadBeats) / kBar) * kBar);
    nextLaunch_ = nextKnob_ = 0;
}

void Arranger::seek(const Arrangement& a, double now)
{
    restart(start_);
    aim(a, now);
}

void Arranger::aim(const Arrangement& a, double now) noexcept
{
    const auto after = [&a](double beat)
    {
        return static_cast<std::size_t>(
            std::find_if(a.events.begin(), a.events.end(), [beat](const auto& e) { return e.beat > beat; }) -
            a.events.begin());
    };
    nextLaunch_ = after(at(now) + kLaunchLeadBeats);
    nextKnob_ = after(at(now));
}

void Arranger::bring(const Arrangement& a, const Arrangement::Event& e, double start, bool fresh)
{
    const auto i = static_cast<std::size_t>(e.pad);
    const double beat = start + e.beat;
    auto& w = waiting_[i];
    if (beat <= sentFor_[i] || (w.there && beat < w.beat)) // a launch asked early has the knobs of its beat already
        return;
    w = {a.padOf(e), beat, e.on, e.launch || (w.there && w.launch), e.restart || (w.there && w.restart), true, fresh};
}

// The next round's first beat as the round recorded over leaves it, a pad the DJ added off again until its own beat
void Arranger::bringFirstBeat(const Arrangement& a)
{
    const auto made = recordedRound(a);
    const Arrangement& next = made != nullptr ? *made : a;
    for (const auto& e : next.events)
        if (e.beat <= 0)
            bring(next, e, launchStart_, true);
    while (nextLaunch_ < a.events.size() && a.events[nextLaunch_].beat <= 0)
        ++nextLaunch_;
}

Arranger::Due Arranger::due(const Arrangement& a, double now, std::uint32_t ready)
{
    Due d;
    if (! playing_ || a.beats <= 0)
        return d;
    for (;;)
    {
        if (nextLaunch_ >= a.events.size())
        {
            if (! a.loop || a.events.empty() || now < launchStart_ + a.beats - kLaunchLeadBeats)
                break;
            launchStart_ += a.beats;
            nextLaunch_ = 0;
            if (recording_ && overdub_)
                bringFirstBeat(a);
            continue;
        }
        const auto& e = a.events[nextLaunch_];
        if (now < launchStart_ + e.beat - kLaunchLeadBeats)
            break;
        if (e.launch)
            bring(a, e, launchStart_);
        ++nextLaunch_;
    }
    for (; nextKnob_ < a.events.size() && now >= start_ + a.events[nextKnob_].beat; ++nextKnob_)
        if (const auto& e = a.events[nextKnob_]; ! e.launch)
            bring(a, e, start_);
    for (std::size_t i = 0; i < waiting_.size(); ++i)
    {
        auto& w = waiting_[i];
        const std::uint32_t bit = 1u << i;
        if (! w.there || (ready & bit) == 0)
            continue;
        (w.launch ? d.launches : d.knobs) |= bit;
        if (w.launch && w.on)
            d.main |= bit;
        if (w.launch && w.fresh)
            d.fresh |= bit;
        if (w.restart && w.on)
            d.restarts |= bit;
        d.to[i] = std::move(w.take);
        sentFor_[i] = w.beat;
        w = {};
    }
    if (now < start_ + a.beats)
        return d;
    if (a.loop)
    {
        start_ += a.beats;
        nextKnob_ = 0;
        d.round = true;
    }
    else
    {
        playing_ = false;
        d.ended = true;
    }
    return d;
}

void Arranger::record(const Arrangement* base, double now)
{
    recording_ = true;
    overdub_ = playing_ && base != nullptr;
    pads_ = {};
    if (! overdub_)
        start_ = std::floor((now + kLaunchLeadBeats) / kBar) * kBar;
    from_ = seen_ = std::max(0.0, at(now));
    first_ = waits_ = ! overdub_;
    waited_ = false;
    if (overdub_ && at(now) >= 0) // the pads as the arrangement has them here: only what differs is new
        for (const auto& e : base->events)
            if (e.beat <= from_)
                pads_[static_cast<std::size_t>(e.pad)] = {base->padOf(e), e.on, -1};
}

void Arranger::capture(double now, const Live& live)
{
    if (! recording_ || full())
        return;
    if (waits_ && (live.main & live.settled) == 0)
    {
        waited_ = true;
        start_ = std::floor((now + kSeenLate) / kBar) * kBar;
        seen_ = std::max(0.0, at(now));
        return;
    }
    waits_ = false;
    seen_ = std::max(seen_, at(now));
    for (std::size_t i = 0; i < pads_.size(); ++i)
    {
        const std::uint32_t bit = 1u << i;
        if ((live.settled & bit) == 0)
            continue;
        auto& was = pads_[i];
        Seen is{live.pads[i], (live.main & bit) != 0, live.launches[i]};
        if (is.take.empty()) // deleted: its take is off from here
            is = {was.take, false, is.launches};
        const bool other = is.on != was.on || ! sameTake(is.take, was.take);
        const bool restart = ! other && is.on && was.launches >= 0 && is.launches != was.launches;
        was.launches = is.launches;
        if (is.take.empty() || (is.on == was.on && is.take == was.take && ! restart))
            continue;
        const bool launch = other || restart;
        const bool there = first_ && ! (waited_ && is.on);
        add(i, is, restart,
            there    ? 0
            : launch ? std::floor(seen_ + kSeenLate)
                     : std::floor(seen_ / kKnobGrid) * kKnobGrid);
        was = std::move(is);
    }
    first_ = false;
}

void Arranger::add(std::size_t pad, const Seen& now, bool restart, double beat)
{
    const auto had = takes_.size();
    const int take = placeOf(takes_, now.take);
    if (takes_.size() > had)
        pool_.retain(now.take.asset);
    const int p = static_cast<int>(pad);
    const auto last =
        std::find_if(events_.rbegin(), events_.rend(), [p](const Arrangement::Event& e) { return e.pad == p; });
    Arrangement::Event e{beat, p, take, now.on, now.take.controls, now.take.countBeats, false, restart};
    if (last != events_.rend() && last->beat >= beat) // a knob turned right after its launch is the launch's
    {
        e.beat = last->beat;
        e.restart = now.on && (restart || last->restart);
        *last = e;
    }
    else
        events_.push_back(e);
}

std::shared_ptr<const Arrangement> Arranger::merged(const Arrangement* base, double from, double to, double beats) const
{
    Arrangement out = base != nullptr ? *base : Arrangement{};
    out.beats = beats;
    std::erase_if(out.events, [from, to](const Arrangement::Event& e) { return e.beat > from && e.beat < to; });
    for (auto e : events_)
    {
        e.take = placeOf(out.takes, takes_[static_cast<std::size_t>(e.take)]);
        out.events.push_back(e);
    }
    out.tidy();
    if (out.events.empty())
        return nullptr;
    return std::make_shared<const Arrangement>(std::move(out));
}

std::shared_ptr<const Arrangement> Arranger::recorded(const Arrangement* base, double now) const
{
    const double end = std::max(seen_, at(now));
    // Stopped a little late, it still ends on the bar just gone
    const double beats = std::max(kBar, std::ceil((end - kLaunchLeadBeats) / kBar) * kBar);
    if (! overdub_ || base == nullptr)
        return merged(nullptr, 0, 0, beats);
    return merged(base, from_, end - kSeenLate, base->loop ? base->beats : std::max(base->beats, beats));
}

std::shared_ptr<const Arrangement> Arranger::recordedRound(const Arrangement& base) const
{
    return merged(&base, from_, base.beats, base.beats);
}

void Arranger::nextRound(const Arrangement& a, double now, std::uint32_t sent)
{
    letGo(sent);
    aim(a, now);
    for (auto& pad : pads_) // as `a` has them on its first beat: only what differs is new
        pad.on = false;
    for (const auto& e : a.events)
        if (e.beat <= 0)
            pads_[static_cast<std::size_t>(e.pad)] = {a.padOf(e), e.on, -1};
}

void Arranger::letGo(std::uint32_t sent)
{
    for (const auto& t : takes_)
        pool_.release(t.asset, sent);
    takes_.clear();
    events_.clear();
    from_ = seen_ = 0;
}

void Arranger::endRecording(std::uint32_t sent)
{
    letGo(sent);
    pads_ = {};
    recording_ = overdub_ = false;
}

void Arranger::drop(std::uint32_t sent)
{
    stop();
    endRecording(sent);
}

void fillLanes(gui::home::ArrangerView& v, const Arrangement& a)
{
    v.beats = a.beats;
    v.loop = a.loop;
    v.lanes.clear();
    v.names.clear();
    for (const auto& t : a.takes)
        v.names.push_back(t.name);
    for (int pad = 0; pad < engine::kTakes; ++pad)
    {
        gui::home::ArrangerView::Lane lane;
        lane.pad = pad;
        const Arrangement::Event* was = nullptr;
        const auto until = [&](double beat)
        {
            if (was == nullptr || ! was->on)
                return;
            auto& blocks = lane.blocks;
            if (! blocks.empty() && blocks.back().to == was->beat && blocks.back().take == was->take && ! was->restart)
                blocks.back().to = beat;
            else
                blocks.push_back({was->beat, beat, was->take});
        };
        for (const auto& e : a.events)
        {
            if (e.pad != pad)
                continue;
            until(e.beat);
            if (! e.launch && e.on)
                lane.turns.push_back(e.beat);
            was = &e;
        }
        until(a.beats);
        if (was != nullptr)
            v.lanes.push_back(std::move(lane));
    }
}
} // namespace app
