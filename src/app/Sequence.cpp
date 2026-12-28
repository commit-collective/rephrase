#include "app/Sequence.h"

#include "app/ShownTakes.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <numeric>

namespace app
{
namespace
{
using gui::home::SequenceView;
using gui::home::TakeCell;

constexpr std::int64_t kParts = 16; // of a beat, that lengths are counted in
constexpr double kStep = 8;         // of a beat, that places are drawn on
constexpr double kSlack = 0.1;      // beats a loop may stray from its place before it moves

double wrap(double x, double length)
{
    const double r = std::fmod(x, length);
    return r < 0 ? r + length : r;
}
// How far apart two places of a loop are, the short way round
double apart(double a, double b, double length)
{
    const double d = wrap(a - b, length);
    return std::min(d, length - d);
}
double stepped(double beats)
{
    return std::round(beats * kStep) / kStep;
}

float roundOf(const TakeCell& c)
{
    return std::max(c.roundBeats > 0 ? c.roundBeats : static_cast<float>(c.beats), 1.0f / static_cast<float>(kParts));
}
bool heard(const TakeCell& c)
{
    return c.state == TakeCell::State::Playing && c.onMain;
}

// What a take waits for or records, at its place on the page. `at` is now on the page.
void fillWait(SequenceView::Row& row, const TakeCell& c, float at, float page, int newBeats)
{
    using S = TakeCell::State;
    using W = SequenceView::Wait;
    const bool again = c.state == S::Playing && c.next != S::Empty;
    const S state = again ? c.next : c.state;
    const auto beats = static_cast<float>(c.beats > 0 && ! again ? c.beats : c.nextBeats > 0 ? c.nextBeats : newBeats);
    const auto place = [&](W wait, float in, float length)
    {
        row.wait = wait;
        row.waitBeats = std::max(in, 0.0f);
        row.from = static_cast<float>(wrap(stepped(static_cast<double>(at + row.waitBeats)), page));
        row.to = std::min(row.from + length, page);
    };
    if (state == S::Armed)
    {
        if (again ? c.nextWaiting : c.waiting) // no beats to start on
            row.wait = W::Records;
        else
            place(W::Records, again ? c.nextWaitBeats : c.waitBeats, beats);
    }
    else if (state == S::Recording)
    {
        const float done = std::clamp(again ? c.nextProgress : c.progress, 0.0f, 1.0f) * beats;
        row.wait = W::Recording;
        row.waitBeats = beats - done;
        row.from = std::max(at - done, 0.0f);
        row.to = std::min(at - done + beats, page);
    }
    else if (c.stacked)
        row.wait = c.onMain ? W::DropsOut : W::DropsIn;
    else if (c.stopWait)
        row.wait = W::Stops;
    else if (c.launchBeats >= 0)
        place(W::Starts, c.launchBeats, roundOf(c));
}
} // namespace

float sequenceBeats(std::span<const float> rounds)
{
    constexpr std::int64_t kBar = 4 * kParts, kMost = 16 * kBar;
    std::int64_t longest = 4 * kBar;
    for (const float r : rounds)
        longest = std::max<std::int64_t>(longest, std::llround(r * static_cast<float>(kParts)));
    for (const std::int64_t least : {4 * kBar, kBar})
    {
        std::int64_t all = least;
        for (const float r : rounds)
            if (all <= kMost)
                all = std::lcm(all, std::max<std::int64_t>(std::llround(r * static_cast<float>(kParts)), 1));
        if (all <= kMost)
            return static_cast<float>(all) / static_cast<float>(kParts);
    }
    const std::int64_t bars = (longest + kBar - 1) / kBar;
    return static_cast<float>(bars * 4);
}

void fillSequence(SequenceView& v, const gui::home::TakesView& takes, const PadPage& page, const SequenceClock& clock)
{
    // The loops heard, and the longest of them, which the sequence starts with. The one it started with stays.
    std::array<float, std::tuple_size_v<decltype(takes.cells)>> rounds{};
    std::size_t count = 0;
    int leads = -1;
    for (std::size_t i = 0; i < takes.cells.size(); ++i)
    {
        const auto& c = takes.cells[i];
        if (! heard(c))
            continue;
        const float round = rounds[count++] = roundOf(c);
        const float most = leads < 0 ? 0 : roundOf(takes.cells[static_cast<std::size_t>(leads)]);
        if (round > most || (round >= most && static_cast<int>(i) == v.leads))
            leads = static_cast<int>(i);
    }
    v.leads = leads;
    v.beats = sequenceBeats(std::span(rounds).first(count));

    // Now, in beats since the bars were first counted. A pause leaves the sequence where it was.
    const TakeCell* lead = leads < 0 ? nullptr : &takes.cells[static_cast<std::size_t>(leads)];
    if (! clock.paused)
    {
        const double leadRound = lead == nullptr ? 1 : roundOf(*lead);
        const double into = lead == nullptr ? 0 : static_cast<double>(lead->progress) * leadRound;
        v.now = clock.beats ? 4 * static_cast<double>(clock.bar) + static_cast<double>(clock.phase) : v.origin + into;
        if (lead == nullptr)
            v.origin = 0; // on the bars
        else if (apart(v.now - into, v.origin, leadRound) > kSlack)
            v.origin = stepped(v.now - into);
    }
    const double page0 = v.beats, since = v.now - v.origin, gone = std::floor(since / page0) * page0;
    v.at = static_cast<float>(since - gone);

    const ShownTakes shown = shownTakes(takes, page);
    v.rowCount = shown.count;
    v.hidden = shown.hidden;
    v.moves = false;
    for (std::size_t i = 0; i < static_cast<std::size_t>(shown.count); ++i)
    {
        auto& row = v.rows[i];
        row = {};
        row.pad = shown.pads[i];
        const auto slot = static_cast<std::size_t>(page.slotOf(row.pad));
        const auto& c = takes.cells[slot];
        row.plays = c.state == TakeCell::State::Playing && (c.onMain || c.launchBeats < 0);
        row.heard = heard(c) && ! clock.paused;
        row.round = roundOf(c);
        const double round = row.round;
        if (heard(c))
        {
            double& start = v.starts[slot];
            const double now = wrap(since - static_cast<double>(c.progress) * round, round);
            if (! clock.paused && (start >= round || apart(now, start, round) > kSlack))
                start = wrap(stepped(now), round);
            const double first = wrap(start - gone, round);
            row.first = static_cast<float>(first > 0 ? first - round : 0);
        }
        fillWait(row, c, v.at, v.beats, takes.lengthBeats);
        v.moves = v.moves || row.plays || row.wait != SequenceView::Wait::None;
    }
}
} // namespace app
