// Home's part of takes read from the players' own tracks (CAPTURE DIRECT): when a press on a pad is one, the pad while
// its track is read, and the take going into it. What part of the track it is comes from app/DirectCut.h, the reading
// from app/TrackReader.h, and the deck heard on LINE IN from app/DeckMatch.h.
#include "app/Home.h"

#include "base/Log.h"
#include "engine/Engine.h"
#include "link/Link.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numeric>
#include <utility>
#include <vector>

namespace app
{
namespace
{
// A take that replaces one MAIN plays goes in this long before its end: a frame of the screen may come between
constexpr double kEarlyMs = 20;
// What PHONES have of a track before where they are, and after it
constexpr double kLeadMs = 100, kAheadMs = 12000;
constexpr double kLongestMs = engine::kLongestTake * 60000.0 / engine::kSlowestBpm;
} // namespace

bool Home::wantsDirect() const noexcept
{
    return reader_ != nullptr && (capture_ == Capture::Direct || (capture_ == Capture::Auto && ! inputSwitched_));
}

void Home::prepareDirect()
{
    auto& v = view_.link;
    const int deck = v.internal == 0 ? v.followed : 0;
    v.direct = false;
    if (! wantsDirect() || deck < 1 || deck > static_cast<int>(waves_.size()))
        return;
    const auto n = static_cast<std::size_t>(deck - 1);
    if (keys_[n].id == 0 || ! waves_[n] || waves_[n]->file.empty() || waves_[n]->grid.empty())
        return;
    reader_->prepare(trackOf(deck));
    v.direct = reader_->state(trackOf(deck)) == TrackReader::State::Ready;
}

TrackReader::Track Home::trackOf(int deck) const
{
    const auto n = static_cast<std::size_t>(deck - 1);
    return {base::os::Ipv4{view_.link.address}, keys_[n], link_->titles().portmapPort, waves_[n]};
}

// The input deck's beats in ms, with the loop LENGTH learns
engine::Grid Home::inputGrid() const
{
    const bool learns = view_.takes.learnLength;
    engine::Grid deck;
    deck.valid = beats_.valid && beats_.bpm > 0;
    if (! deck.valid)
        return deck;
    deck.anchor = {beats_.beatMs, beats_.barBeat, beats_.trackBeat};
    deck.framesPerBeat = 60000.0 / beats_.bpm;
    deck.loopBeats = learns ? beats_.loopBeats : 0;
    deck.loopFirst = learns ? beats_.loopFirst : 0;
    deck.deck = beats_.deck;
    deck.track = beats_.track;
    return deck;
}

// What a pad or REC records, read from the input deck's track: false when it is LINE IN's
bool Home::direct(int slot, bool retro, bool spare, const std::optional<PastBars::Span>& bars)
{
    const auto& v = view_.link;
    if (! v.direct || ! beats_.valid || beats_.deck != v.followed)
        return false;
    const bool learns = view_.takes.learnLength;
    if (v.looping && (v.loopBeats == 0 || v.loopFirst == 0)) // it loops, and over what is not known
        return false;
    if (learns && view_.loop.on) // MAIN's loop sets the length and the place, which the track knows nothing of
        return false;
    const engine::Grid deck = inputGrid();
    const int beats = bars ? bars->beats : engine::takeBeats(deck.loopBeats, view_.takes.lengthBeats);
    const double asked = askedMs_ >= 0 ? askedMs_ : lastFrameMs_;
    // From the press on, but not on beats the deck did not play since: it may have stopped or jumped
    const double since = past_.steadyMs().value_or(beats_.beatMs) - deck.framesPerBeat / 4;
    const double now = retro ? lastFrameMs_ : std::max(asked - engine::kGraceMs, since);
    const auto n = static_cast<std::size_t>(v.followed - 1);
    if (retro && past_.brokenMs() > 0)
    {
        const auto last = engine::retroBeats(deck, now, view_.takes.gridBeats, beats);
        const double startMs = bars ? bars->startMs : last ? last->start.frame : lastFrameMs_;
        if (startMs < past_.brokenMs() - deck.framesPerBeat / 4)
        {
            APP_LOG_INFO("direct", "TAKE %d from LINE IN: deck %d jumped in its track", slot + 1, v.followed);
            return false;
        }
    }
    const std::span<const prolink::GridBeat> grid{waves_[n]->grid};
    auto cut = bars ? cutOf(std::span{bars->track}.first(static_cast<std::size_t>(beats)), grid, kLongestMs)
                    : directCut(deck, now, view_.takes.gridBeats, beats, retro, grid, kLongestMs, beats_.loopBeats,
                                beats_.loopFirst);
    if (! cut)
    {
        APP_LOG_INFO("direct", "TAKE %d from LINE IN: no place in deck %d's track", slot + 1, v.followed);
        return false;
    }
    const auto start = engine::nextStart(deck, now, view_.takes.gridBeats);
    readTake(slot, spare, std::move(*cut),
             start && ! retro ? (start->frame - lastFrameMs_) / deck.framesPerBeat + beats : 0);
    return true;
}

// Has the input deck's track read for a pad. `beatsLeft`: until the deck has played it all, 0 for a take to have now
void Home::readTake(int slot, bool spare, DirectCut cut, double beatsLeft)
{
    const auto& v = view_.link;
    const auto i = static_cast<std::size_t>(slot);
    auto& d = directs_[i];
    d = {};
    d.ticket = ++lastTicket_ == 0 ? ++lastTicket_ : lastTicket_;
    d.spare = spare;
    d.over = snap_.takes[i].state == engine::TakeState::Playing ? snap_.takes[i].id : 0;
    d.beats = cut.beats;
    d.key = keys_[static_cast<std::size_t>(v.followed - 1)];
    if (beatsLeft > 0)
    {
        d.atMs = lastFrameMs_;
        d.bpm = beats_.bpm;
        d.beatsLeft = beatsLeft;
    }
    d.source = {v.titleState == gui::home::LinkView::Title::Found ? v.title : std::string{},
                cut.beats * 60000.0 / cut.lengthMs(), v.followed, v.trackSource, v.trackId};
    APP_LOG_INFO("direct", "TAKE %d from deck %d: %d beats, %zu parts, from %.0f ms", slot + 1, v.followed, cut.beats,
                 cut.stretches.size(), cut.stretches.front().fromMs);
    reader_->read({d.ticket, trackOf(v.followed), std::move(cut), static_cast<std::uint32_t>(sampleRate_)});
    coverDirects();
}

// SAMPLING's window on the input deck's track, open while its page shows and the track can be read
void Home::openWindow()
{
    const auto& v = view_.link;
    if (gui::home::frameOf(view_) != gui::home::Frame::Capture)
        return window_.close();
    DirectWindow::Input in;
    if (v.direct)
    {
        const auto n = static_cast<std::size_t>(v.followed - 1);
        in.track = keys_[n];
        in.grid = waves_[n]->grid;
        in.now = beatAt(in.grid, deckClocks_[n].positionMs);
        const auto& t = view_.takes;
        const auto loop = t.learnLength ? static_cast<std::uint32_t>(t.loopBeats) : 0;
        in.length = engine::takeBeats(loop, t.lengthBeats);
        if (t.learnLength && beats_.loopFirst != 0 && static_cast<int>(beats_.loopBeats) == in.length)
        {
            in.loopFirst = static_cast<int>(beats_.loopFirst);
            in.loop = in.length;
        }
        in.longestMs = kLongestMs;
    }
    window_.follow(in);
}

// The track that DIRECT reads in PHONES, in place of LINE IN, while the input monitor is on: where the deck is, or
// round a window that was moved, which a stopped deck does not silence
void Home::hearTrack(double nowMs)
{
    const auto& v = view_.link;
    engine_.setInputMonitor(view_.inputMonitor && ! v.direct);
    if (reader_ == nullptr)
        return;
    engine::TrackPlace p;
    TrackReader::Feed f;
    const bool moved = window_.on() && window_.pinned();
    const auto n = static_cast<std::size_t>(std::max(v.followed, 1) - 1);
    const bool plays = v.direct && deckClocks_[n].playing && deckClocks_[n].positionMs >= 0;
    if (! moved || plays)
        stillMs_ = -1;
    if (view_.inputMonitor && v.direct && (plays || moved))
    {
        if (heardId_ == 0 || ! (heardOf_ == keys_[n]) || heardWave_ != waves_[n].get())
        {
            heardOf_ = keys_[n];
            heardWave_ = waves_[n].get();
            heardId_ = static_cast<std::uint8_t>(heardId_ % 127 + 1);
        }
        p.id = heardId_;
        p.atNs = static_cast<std::int64_t>(nowMs * 1e6);
        p.speed = plays ? deckClocks_[n].rate : 1;
        p.ms = deckClocks_[n].positionMs;
        f = {trackOf(v.followed), heardId_, p.ms - kLeadMs, p.ms + kAheadMs, &engine_.trackSound()};
        if (moved)
        {
            const std::span<const prolink::GridBeat> grid{waves_[n]->grid};
            const double first = window_.first(), beats = window_.beats();
            p.fromMs = msAt(grid, first);
            p.toMs = msAt(grid, first + beats);
            if (stillMs_ < 0)
                stillMs_ = nowMs;
            const auto wrap = [](double x, double by) { return x - by * std::floor(x / by); };
            p.ms = plays ? msAt(grid, first + wrap(window_.now() - first, beats))
                         : p.fromMs + wrap(nowMs - stillMs_, p.toMs - p.fromMs);
            f.fromMs = p.fromMs - kLeadMs;
            f.toMs = p.toMs + kLeadMs;
        }
    }
    engine_.trackSound().place(p);
    reader_->feed(std::move(f));
}

// The deck's lane as SAMPLING shows it: round the window when that was moved, and where it stands when it is paused
void Home::centreOnWindow(DeckClock& deck, double nowMs) const
{
    if (! window_.on() || (! window_.pinned() && deck.clock.valid))
        return;
    const std::span<const prolink::GridBeat> grid{deck.wave->grid};
    const double centre = window_.centre(), phase = barPhase(grid, centre);
    const auto at = std::clamp(static_cast<std::size_t>(std::max(centre, 1.0)), std::size_t{1}, grid.size()) - 1;
    const double bpm = deck.clock.valid ? deck.clock.bpm : grid[at].bpm100 / 100.0 * deck.rate;
    if (! (bpm > 0))
        return;
    deck.clock = {true, nowMs - (phase - std::floor(phase)) * 60000 / bpm, static_cast<int>(phase) + 1, bpm};
    deck.positionMs = std::max(msAt(grid, centre), 0.0);
    deck.playing = false; // it does not scroll
}

// The window goes on a pad at once, the beats still to come too
bool Home::takeWindow(int slot, bool spare)
{
    if (switchWaits(slot))
        return false;
    std::vector<std::uint32_t> beats(static_cast<std::size_t>(window_.beats()));
    std::iota(beats.begin(), beats.end(), static_cast<std::uint32_t>(window_.first()));
    auto cut = cutOf(beats, waves_[static_cast<std::size_t>(view_.link.followed - 1)]->grid, kLongestMs);
    if (! cut)
    {
        notify("THESE BARS CANNOT BE READ");
        return false;
    }
    readTake(slot, spare, std::move(*cut), 0);
    return true;
}

bool Home::cancelDirect(int slot)
{
    auto& d = directs_[static_cast<std::size_t>(slot)];
    if (d.ticket == 0)
        return false;
    liftDirects();
    reader_->cancel(d.ticket);
    d = {}; // what is read of it already is dropped when it comes
    coverDirects();
    APP_LOG_INFO("direct", "TAKE %d cancelled", slot + 1);
    return true;
}

// A pad waits for its track as an armed one does, for all that asks what the pads do
void Home::coverDirects()
{
    using S = engine::TakeState;
    for (std::size_t i = 0; i < directs_.size(); ++i)
    {
        auto& d = directs_[i];
        auto& t = snap_.takes[i];
        if (d.ticket == 0 || d.covers)
            continue;
        auto& shown = t.state == S::Empty ? t.state : t.next;
        if (shown != S::Empty) // the engine records there, or the take fades out
            continue;
        shown = S::Armed;
        d.covers = true;
    }
}

void Home::liftDirects()
{
    using S = engine::TakeState;
    for (std::size_t i = 0; i < directs_.size(); ++i)
        if (std::exchange(directs_[i].covers, false))
            (snap_.takes[i].state == S::Armed ? snap_.takes[i].state : snap_.takes[i].next) = S::Empty;
}

void Home::takeSnapshot()
{
    snap_ = engine_.takes();
    for (auto& d : directs_)
        d.covers = false;
    coverDirects();
}

// Takes what was read, and puts in the takes that can go in
void Home::landDirects(double nowMs)
{
    if (reader_ == nullptr)
        return;
    for (auto& d : directs_) // counted in the deck's beats, its tempo may change meanwhile
    {
        if (d.ticket == 0)
            continue;
        d.beatsLeft -= (nowMs - std::exchange(d.atMs, nowMs)) * d.bpm / 60000;
        if (const auto& c = deckClocks_[static_cast<std::size_t>(d.source.deck - 1)].clock; c.valid && c.bpm > 0)
            d.bpm = c.bpm;
    }
    for (TrackReader::Result r; reader_->popResult(r);)
    {
        const auto at = std::find_if(directs_.begin(), directs_.end(),
                                     [&r](const auto& d) { return d.ticket != 0 && d.ticket == r.ticket; });
        if (at == directs_.end())
            continue; // cancelled
        if (! r.audio.empty())
        {
            at->audio = std::move(r.audio);
            continue;
        }
        const auto slot = static_cast<int>(at - directs_.begin());
        notify("TAKE " + std::to_string(slot + 1) + ": " + r.error);
        cancelDirect(slot);
    }
    if (std::none_of(directs_.begin(), directs_.end(), [](const auto& d) { return ! d.audio.empty(); }))
        return;
    liftDirects();
    for (std::size_t i = 0; i < directs_.size(); ++i)
        if (! directs_[i].audio.empty() && landDirect(static_cast<int>(i), nowMs))
            directs_[i] = {};
    coverDirects();
}

// True when it is done with: in its pad, or given up
bool Home::landDirect(int slot, double nowMs)
{
    using S = engine::TakeState;
    auto& d = directs_[static_cast<std::size_t>(slot)];
    const auto& t = snap_.takes[static_cast<std::size_t>(slot)];
    const std::string pad = "TAKE " + std::to_string(slot + 1);
    if (applying(slot, snap_) || t.clearing || t.state == S::Armed || t.state == S::Recording)
        return false;
    const bool main = t.state == S::Playing && (t.onMain || t.startWait);
    if (d.spare && (main || t.switching || gate_.on()))
    {
        notify(pad + " STAYS: IT IS ON MAIN OR ABOUT TO BE");
        return true;
    }
    if ((t.state == S::Playing ? t.id : 0) != d.over) // the pad was emptied or filled meanwhile
    {
        APP_LOG_INFO("direct", "%s dropped: its pad changed", pad.c_str());
        return true;
    }
    if (main && d.beatsLeft * 60000 > kEarlyMs * d.bpm) // MAIN keeps the old one until the new one would be whole
        return false;
    // As for a step of the history (canStep), without a word: it goes in as soon as it can
    if (recording() || switching() || ! engine_.editsApplied(snap_.applied) || ! keepSteps(nowMs, true))
        return false;
    editMs_ = -1;
    const auto length = static_cast<std::uint32_t>(d.audio.size() / 2);
    auto asset = audio_.add(d.audio.data(), length);
    while (! asset.valid() && freeHistory())
        asset = audio_.add(d.audio.data(), length);
    if (! asset.valid())
    {
        notify(memoryNote(steps_.holding()));
        return true;
    }
    const Session was = steps_.current();
    Session with = was;
    auto& take = with.at(static_cast<std::size_t>(slot));
    take = {};
    take.asset = asset;
    take.id = snap_.lastId + 1 == 0 ? 1 : snap_.lastId + 1; // no take records, so none is given it meanwhile
    take.cutBeats = d.beats;
    take.cutFramesPerBeat = static_cast<double>(length) / d.beats;
    take.controls = engine::freshControls(warp_);
    take.name = takeName(takeName_, takeFields(d.source, d.source.tempo, d.beats, ++takesCut_));
    take.source = d.source;
    apply(was, with, ! main, main);
    if (applying(slot, snap_))
    {
        APP_LOG_INFO("direct", "%s finished: %d beats at %.2f BPM, named %s", pad.c_str(), d.beats, d.source.tempo,
                     take.name.c_str());
        splitAhead(slot, asset);
    }
    audio_.release(asset, engine_.sent()); // the pad holds it
    return true;
}
} // namespace app
