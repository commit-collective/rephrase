// Home's part of takes read from the players' own tracks (INPUT on a deck or LIBRARY): when a press on a pad is one,
// the pad while its track is read, and the take going into it. What part of the track it is comes from app/DirectCut.h,
// and the reading from app/TrackReader.h.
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

// The input's track first, then those INPUT can go to: they are open by the time it does
void Home::prepareDirect()
{
    auto& v = view_.link;
    v.fromTrack = fromLibrary() || gui::home::deckInput(picked_);
    v.direct = false;
    if (reader_ == nullptr)
        return;
    const auto now = trackPlace();
    if (link_ != nullptr)
    {
        std::vector<TrackReader::Track> tracks;
        const auto add = [&](std::size_t n)
        {
            if (keys_[n].id != 0 && waves_[n] && ! waves_[n]->file.empty() && ! waves_[n]->grid.empty())
                tracks.push_back(trackAt(n));
        };
        if (now < waves_.size())
            add(now);
        for (std::size_t n = 0; n < waves_.size(); ++n)
            if (n != now)
                add(n);
        reader_->prepare(std::move(tracks));
    }
    v.direct = v.fromTrack && trackState().state == TrackReader::State::Ready;
}

std::size_t Home::trackPlace() const noexcept
{
    const auto& v = view_.link;
    if (fromLibrary())
        return prolink::Titles::kListedWave;
    const bool deck = v.internal == 0 && v.followed >= 1 && v.followed <= prolink::Titles::kDeckWaves;
    return deck ? static_cast<std::size_t>(v.followed - 1) : waves_.size();
}

const DeckClock& Home::trackClock() const noexcept
{
    return fromLibrary() ? libraryClock_ : deckClocks_[trackPlace()];
}

TrackReader::Track Home::trackAt(std::size_t place) const
{
    return {base::os::Ipv4{view_.link.address}, keys_[place], link_->titles().portmapPort, waves_[place]};
}

// A track from a drive's list goes to INPUT. False while a take records from another input.
bool Home::loadTrack(ListedInput track)
{
    setInput(gui::home::kInputLibrary);
    if (! fromLibrary())
        return false;
    listed_ = std::move(track);
    followLink(lastFrameMs_);
    openWindow(); // the last track's is gone for the next press
    notify({});   // it may have asked for a track
    APP_LOG_INFO("direct", "LIBRARY track %u", static_cast<unsigned>(listed_.key.id));
    return true;
}

// Those the players say they have, and those the decks play from, should a player not say
std::vector<Home::DeckDrive> Home::deckDrives() const
{
    std::vector<DeckDrive> drives;
    if (link_ == nullptr)
        return drives;
    const auto& players = link_->read().link.players;
    for (int n = 1; n <= prolink::kMaxPlayer; ++n)
    {
        const auto& p = players[static_cast<std::size_t>(n)];
        if (! p.present)
            continue;
        for (const int slot : {prolink::kUsbSlot, prolink::kSdSlot})
            if ((slot == prolink::kUsbSlot ? p.usb : p.sd) ||
                std::any_of(players.begin(), players.end(), [&](const auto& d)
                            { return d.present && d.trackId != 0 && d.trackSource == n && d.trackSlot == slot; }))
                drives.push_back({{p.address, slot}, n});
    }
    return drives;
}

Home::TrackState Home::trackState() const
{
    using A = prolink::TitleAnswer::State;
    using S = TrackReader::State;
    const bool library = fromLibrary();
    const auto n = trackPlace();
    if (link_ == nullptr || reader_ == nullptr)
        return {S::Failed, library ? "NO LIBRARY WITHOUT THE LINK" : "NO DECK TO TAKE FROM"};
    if (n >= waves_.size())
        return {S::Failed, "NO DECK TO TAKE FROM"};
    if (keys_[n].id == 0)
        return {S::Failed, library ? "PRESS SELECT TO PICK A TRACK" : "NO REKORDBOX TRACK ON THE DECK"};
    const TrackState failed{S::Failed, "THE TRACK CANNOT BE READ"}, reading{S::Unknown, "READING THE TRACK"};
    const auto a = link_->titles().wave(static_cast<int>(n));
    if (a.key == keys_[n] && a.state == A::Failed)
        return failed;
    if (! waves_[n])
        return reading;
    if (waves_[n]->grid.empty())
        return {S::Failed, "REKORDBOX HAS NO BEATS FOR IT"};
    if (waves_[n]->file.empty())
        return failed;
    const auto state = reader_->state(trackAt(n));
    return state == S::Failed ? failed : state == S::Unknown ? reading : TrackState{state, "THIS PART CANNOT BE TAKEN"};
}

void Home::refuseTrack()
{
    notify(trackState().why);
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

// What a pad or REC takes with no window open, read from the input deck's track as the deck plays it. False when it is
// refused.
bool Home::takePlayed(int slot, bool retro, bool spare, const std::optional<PastBars::Span>& bars)
{
    const auto& v = view_.link;
    const auto refuse = [this](const char* why)
    {
        notify(why);
        return false;
    };
    if (! v.direct || fromLibrary())
    {
        refuseTrack();
        return false;
    }
    if (! beats_.valid || beats_.deck != v.followed)
        return refuse("THE DECK GIVES NO BEATS YET");
    if (v.looping && (v.loopBeats == 0 || v.loopFirst == 0))
        return refuse("THE DECK'S LOOP IS NOT KNOWN YET");
    const engine::Grid deck = inputGrid();
    const int beats = bars ? bars->beats : engine::takeBeats(deck.loopBeats, view_.takes.lengthBeats);
    const double asked = askedMs_ >= 0 ? askedMs_ : lastFrameMs_;
    // From the press on, but not on beats the deck did not play since: it may have stopped or jumped
    const double since = past_.steadyMs().value_or(beats_.beatMs) - deck.framesPerBeat / 4;
    const double now = retro ? lastFrameMs_ : std::max(asked - engine::kGraceMs, since);
    const auto n = trackPlace();
    if (retro && past_.brokenMs() > 0)
    {
        const auto last = engine::retroBeats(deck, now, view_.takes.gridBeats, beats);
        const double startMs = bars ? bars->startMs : last ? last->start.frame : lastFrameMs_;
        if (startMs < past_.brokenMs() - deck.framesPerBeat / 4)
            return refuse("THE DECK JUMPED IN THESE BARS");
    }
    const std::span<const prolink::GridBeat> grid{waves_[n]->grid};
    auto cut = bars ? cutOf(std::span{bars->track}.first(static_cast<std::size_t>(beats)), grid, kLongestMs)
                    : directCut(deck, now, view_.takes.gridBeats, beats, retro, grid, kLongestMs, beats_.loopBeats,
                                beats_.loopFirst);
    if (! cut)
        return refuse("THESE BARS CANNOT BE READ");
    notify({}); // what a press before this one was refused for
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
    d.key = keys_[trackPlace()];
    if (beatsLeft > 0)
    {
        d.atMs = lastFrameMs_;
        d.bpm = beats_.bpm;
        d.beatsLeft = beatsLeft;
    }
    const double tempo = cut.beats * 60000.0 / cut.lengthMs();
    if (fromLibrary())
        d.source = {listed_.title, tempo, 0, 0, listed_.key.id};
    else
        d.source = {v.titleState == gui::home::LinkView::Title::Found ? v.title : std::string{}, tempo, v.followed,
                    v.trackSource, v.trackId};
    APP_LOG_INFO("direct", "TAKE %d from %s %d: %d beats, %zu parts, from %.0f ms", slot + 1,
                 fromLibrary() ? "the library, deck" : "deck", d.source.deck, cut.beats, cut.stretches.size(),
                 cut.stretches.front().fromMs);
    reader_->read({d.ticket, trackAt(trackPlace()), std::move(cut), static_cast<std::uint32_t>(sampleRate_)});
    coverDirects();
}

// SAMPLING's window on the input deck's track, open while its page shows and the track can be read. The library's track
// has nothing else to take, so its window is open on every page.
void Home::openWindow()
{
    const auto& v = view_.link;
    const bool library = fromLibrary();
    if (! library && gui::home::frameOf(view_) != gui::home::Frame::Capture)
        return window_.close();
    DirectWindow::Input in;
    if (v.direct)
    {
        const auto n = trackPlace();
        in.track = keys_[n];
        in.grid = waves_[n]->grid;
        in.still = library;
        in.now = beatAt(in.grid, trackClock().positionMs);
        const auto& t = view_.takes;
        const auto loop = t.learnLength ? static_cast<std::uint32_t>(t.loopBeats) : 0;
        in.length = engine::takeBeats(loop, t.lengthBeats);
        if (! library && t.learnLength && beats_.loopFirst != 0 && static_cast<int>(beats_.loopBeats) == in.length)
        {
            in.loopFirst = static_cast<int>(beats_.loopFirst);
            in.loop = in.length;
        }
        in.longestMs = kLongestMs;
    }
    window_.follow(in);
}

// The track that takes are read from in PHONES, never LINE IN with it, while the input monitor is on: where the deck
// is, round its loop with it, or round a window that was moved. That one goes on the deck's bars, the library's on the
// takes' clock, and a stopped deck does not silence it.
void Home::hearTrack(double nowMs)
{
    const auto& v = view_.link;
    engine_.setInputMonitor(view_.inputMonitor && ! v.fromTrack);
    if (reader_ == nullptr)
        return;
    engine::TrackPlace p;
    TrackReader::Feed f;
    const bool moved = window_.on() && window_.pinned();
    const bool library = fromLibrary();
    const bool plays = v.direct && trackClock().playing && trackClock().positionMs >= 0;
    const bool heard = view_.inputMonitor && v.direct && (plays || moved);
    if (! heard || ! moved)
        round_.stop();
    heardBeat_ = -1;
    if (heard)
    {
        const auto n = trackPlace();
        if (heardId_ == 0 || ! (heardOf_ == keys_[n]) || heardWave_ != waves_[n].get())
        {
            heardOf_ = keys_[n];
            heardWave_ = waves_[n].get();
            heardId_ = static_cast<std::uint8_t>(heardId_ % 127 + 1);
        }
        p.id = heardId_;
        p.atNs = static_cast<std::int64_t>(nowMs * 1e6);
        p.speed = plays ? trackClock().rate : 1;
        p.ms = trackClock().positionMs;
        f = {trackAt(n), heardId_, p.ms - kLeadMs, p.ms + kAheadMs, &engine_.trackSound()};
        const std::span<const prolink::GridBeat> grid{waves_[n]->grid};
        if (moved)
        {
            const auto& c = library ? masterBeats_ : beats_;
            const WindowRound::Clock clock{c.valid && c.bpm > 0 && (library || plays),
                                           std::max(c.barBeat, 1) - 1 + (nowMs - c.beatMs) * c.bpm / 60000, c.bpm,
                                           library && halfDouble_};
            const auto at = round_.at(grid, window_.first(), window_.beats(), clock, nowMs);
            heardBeat_ = at.beat;
            if (library)
                window_.playing(at.beat);
            p.ms = msAt(grid, at.beat);
            p.speed = at.speed;
            p.fromMs = msAt(grid, window_.first());
            p.toMs = msAt(grid, window_.first() + window_.beats());
            f.fromMs = p.fromMs - kLeadMs;
            f.toMs = p.toMs + kLeadMs;
        }
        else if (const auto loop = loopSpan(grid, beats_.loopFirst, beats_.loopBeats, beats_.trackBeat, kLongestMs))
        {
            p.fromMs = loop->fromMs;
            p.toMs = loop->toMs;
            p.ms = loop->at(p.ms);
            f.fromMs = p.fromMs - kLeadMs;
            // What comes after a short loop is there when the deck leaves it. With a long one it may not fit.
            f.toMs = p.toMs + (p.toMs - p.fromMs <= kLongestMs / 4 ? kAheadMs : kLeadMs);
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
    const auto n = trackPlace();
    if (! view_.link.direct || n >= waves_.size() || ! waves_[n])
    {
        refuseTrack();
        return false;
    }
    std::vector<std::uint32_t> beats(static_cast<std::size_t>(window_.beats()));
    std::iota(beats.begin(), beats.end(), static_cast<std::uint32_t>(window_.first()));
    auto cut = cutOf(beats, waves_[n]->grid, kLongestMs);
    if (! cut)
    {
        notify("THESE BARS CANNOT BE READ");
        return false;
    }
    notify({}); // what a press before this one was refused for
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
        if (d.source.deck == 0) // the library's, there as soon as it is read
            continue;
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
        APP_LOG_INFO("direct", "%s finished: %d beats at %.2f BPM", pad.c_str(), d.beats, d.source.tempo);
        splitAhead(slot, asset);
    }
    audio_.release(asset, engine_.sent()); // the pad holds it
    return true;
}
} // namespace app
