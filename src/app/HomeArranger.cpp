// Home's part of the arrangement: the pads recorded into it and moved by it, and its screen. The recorder and the
// player are app/Arranger.h, where it is kept is the undo history.
#include "app/Home.h"

#include "gui/screens/home/HomeLayout.h"

#include "base/Log.h"
#include "engine/Engine.h"

#include <cmath>
#include <memory>

namespace app
{
namespace
{
constexpr double kLanesEveryMs = 500; // the screen's lanes while it records

std::uint32_t bitOf(std::size_t pad) noexcept
{
    return 1u << pad;
}

bool sameTake(const PadTake& a, const PadTake& b) noexcept
{
    return a.asset == b.asset && a.id == b.id;
}

bool sameKnobs(const PadTake& a, const PadTake& b) noexcept
{
    return a.controls == b.controls && a.countBeats == b.countBeats;
}
} // namespace

Arranger::Live Home::livePads() const
{
    Arranger::Live live;
    live.pads = session(snap_);
    const bool sent = static_cast<std::int32_t>(snap_.applied - armedAt_) < 0; // a switch the snapshot has not yet
    for (std::size_t i = 0; i < snap_.takes.size(); ++i)
    {
        const auto& t = snap_.takes[i];
        const bool plays = t.state == engine::TakeState::Playing && ! t.clearing;
        if (plays && t.onMain)
            live.main |= bitOf(i);
        live.launches[i] = t.launches;
        const auto& pad = padAudio_[i];
        const bool kept = plays ? pad.asset.valid() && pad.id == t.id : ! pad.asset.valid();
        if (! sent && kept && ! applying(static_cast<int>(i), snap_))
            live.settled |= bitOf(i);
    }
    return live;
}

std::uint32_t Home::arrangeable(std::uint32_t settled) const noexcept
{
    using S = engine::TakeState;
    for (std::size_t i = 0; i < snap_.takes.size(); ++i)
        if (const auto& t = snap_.takes[i];
            t.state == S::Armed || t.state == S::Recording || t.next != S::Empty || recordedFrom(static_cast<int>(i)))
            settled &= ~bitOf(i);
    return settled;
}

// Before the frame's edits are kept as steps: the pads are seen as they are, then moved
void Home::runArranger(double nowMs)
{
    const auto& t = view_.timeline;
    const Arrangement* a = steps_.arrangement();
    if (t.beats && (arranger_.playing() || arranger_.recording()))
    {
        const double now = arrangerNow();
        if (a != arranged_ && arranger_.playing()) // an undo, or an edit of it
        {
            dropMix("THE ARRANGEMENT CHANGED, NO WAV");
            if (a != nullptr)
                arranger_.seek(*a, now);
            else
                arranger_.stop();
        }
        const auto live = livePads();
        arranger_.capture(now, live);
        if (arranger_.full())
        {
            endArrangement();
            notify("THE ARRANGEMENT IS FULL");
        }
        else if (a != nullptr && arranger_.playing())
        {
            const auto due = arranger_.due(*a, now, arrangeable(live.settled));
            followArrangement(due, live);
            if (due.round && arranger_.recording())
            {
                if (auto next = arranger_.recordedRound(*a); next != nullptr)
                    arrange(std::move(next));
                arranger_.nextRound(*steps_.arrangement(), now, engine_.sent());
            }
            if (due.ended && ! arranger_.recording())
                notify("THE ARRANGEMENT IS OVER");
        }
    }
    runMix();
    a = steps_.arrangement();
    fillArranger(a, nowMs);
    arranged_ = a;
}

// The pads go where the arrangement has them now. One the DJ gave another take is theirs until the arrangement plays
// again, and a knob they turned until the pad's next launch.
void Home::followArrangement(const Arranger::Due& due, const Arranger::Live& live)
{
    const Session& from = live.pads;
    Session to = from;
    std::uint32_t launches = 0;
    const auto change = [&](std::size_t i)
    {
        arrangedFirst_ = arrangedFirst_ || ! sameTake(from[i], due.to[i]) || ! sameKnobs(from[i], due.to[i]);
        to[i] = due.to[i];
    };
    for (std::size_t i = 0; i < to.size(); ++i)
    {
        const std::uint32_t bit = bitOf(i);
        if (((due.launches | due.knobs) & bit) == 0)
            continue;
        const auto& want = due.to[i];
        auto& last = arrangedTo_[i];
        const bool known = (arrangedPads_ & bit) != 0;
        if (known && (due.fresh & bit) == 0 && ! sameTake(from[i], last) && ! sameTake(from[i], want))
            continue;
        if ((due.launches & bit) == 0)
        {
            if (! known || ! sameKnobs(from[i], last) || ! sameTake(from[i], want))
                continue;
            change(i);
        }
        else if (audio_.frames(want.asset) == nullptr)
            continue;
        else if (! sameTake(from[i], want) || ! sameKnobs(from[i], want) ||
                 (((live.main ^ due.main) | due.restarts) & bit) != 0)
        {
            change(i);
            launches |= bit;
        }
        last = want;
        arrangedPads_ |= bit;
    }
    Session knobs = to;
    for (std::size_t i = 0; i < knobs.size(); ++i)
        if ((launches & bitOf(i)) != 0)
            knobs[i] = from[i];
    apply(from, knobs);
    if (launches == 0)
        return;
    if (! switchPads(from, to, due.main, launches, due.restarts, 1))
        return;
    switchFor_ = SwitchFor::Arrangement;
    stemStep_ = false;
}

// What the arrangement moved is no step of its own: the DJ's own edits are what an undo takes back. The pads as it
// first set them are one, to come back to what was there before it played.
void Home::followSteps(const Session& now)
{
    if (! arrangedFollows_)
    {
        arrangedFollows_ = arrangedFirst_;
        return;
    }
    Session with = steps_.current();
    for (std::size_t i = 0; i < now.size(); ++i)
        if ((arrangedPads_ & bitOf(i)) != 0 && sameTake(now[i], arrangedTo_[i]) && sameKnobs(now[i], arrangedTo_[i]))
            with[i] = now[i];
    if (! (with == steps_.current()))
        steps_.follow(with, engine_.sent());
}

void Home::playArrangement()
{
    if (arranger_.recording())
        return endArrangement();
    if (arranger_.playing())
    {
        arranger_.stop();
        notify("ARRANGEMENT STOPPED");
        dropMix("STOPPED, NO WAV");
        return;
    }
    if (startArrangement())
        notify("ARRANGEMENT FROM THE NEXT BAR");
}

bool Home::startArrangement()
{
    const auto refused = [&](const char* why)
    {
        notify(why);
        return false;
    };
    if (steps_.arrangement() == nullptr)
        return refused("NO ARRANGEMENT YET, RECORD ONE ON PATTERN");
    if (! view_.timeline.beats)
        return refused("NO BEATS TO PLAY IT ON");
    if (! canStep("ARRANGEMENT"))
        return false;
    if (view_.transport.state == gui::home::TransportView::State::Paused)
        transport(engine::TakeCommand::Kind::Play);
    arrangedPads_ = 0;
    arrangedFirst_ = arrangedFollows_ = false;
    wakeClock((kLaunchLeadBeats + 0.1) * 60000.0 / masterBeats_.bpm); // its first launches go that much ahead
    arranger_.play(arrangerNow());
    APP_LOG_INFO("arranger", "PLAY, %.0f beats", steps_.arrangement()->beats);
    return true;
}

void Home::writeArrangement()
{
    if (mix_.share() >= 0)
        return dropMix("NO WAV KEPT");
    if (arranger_.recording())
        return notify("END THE RECORDING FIRST");
    if (! mix_.available())
        return notify("NO STICK TO WRITE A WAV TO");
    if (! stickWritable() || ! startArrangement())
        return;
    for (engine::MixBlock b; engine_.popMix(b);) // left of another file
        ;
    const double now = arrangerNow();
    mix_.start(now - arranger_.at(now), steps_.arrangement()->beats);
    engine_.setMixCopy(true);
    notify("WAV FROM THE NEXT BAR");
}

void Home::runMix()
{
    if (mix_.running())
    {
        if (! view_.timeline.beats)
            return dropMix("THE BEATS ARE GONE, NO WAV");
        for (engine::MixBlock b; engine_.popMix(b);)
            mix_.add(b, arrangerNow());
        if (! mix_.running())
            engine_.setMixCopy(false);
    }
    if (const auto done = mix_.update())
    {
        engine_.setMixCopy(false);
        const bool whole = done->error.empty();
        notify(whole ? "SAVED AS " + std::string(kArrangementsFolder) + "/" + done->name : "NO WAV: " + done->error);
        APP_LOG_INFO("arranger", "WAV %s", whole ? done->name.c_str() : done->error.c_str());
    }
}

// Gives up the WAV being made, if any
void Home::dropMix(const char* why)
{
    if (mix_.share() < 0)
        return;
    if (! mix_.cancel())
        return;
    engine_.setMixCopy(false);
    notify(why);
    APP_LOG_INFO("arranger", "WAV given up");
}

void Home::recordArrangement()
{
    if (arranger_.recording())
        return endArrangement();
    if (! view_.timeline.beats)
        return notify("NO BEATS TO RECORD IT ON");
    if (mix_.share() >= 0)
        return notify("THE WAV IS BEING MADE");
    const bool over = arranger_.playing();
    wakeClock();
    arranger_.record(steps_.arrangement(), arrangerNow());
    notify(over ? "RECORDING OVER THE ARRANGEMENT" : "RECORDING THE ARRANGEMENT");
    APP_LOG_INFO("arranger", "RECORD%s", over ? " over it" : "");
}

void Home::arrange(std::shared_ptr<const Arrangement> a)
{
    steps_.arrange(std::move(a), engine_.sent());
    stemStep_ = false; // what is added to a stem switch is no part of it
}

// Recording stops, what it has the arrangement from here on. One recorded over plays on.
void Home::endArrangement()
{
    if (! arranger_.recording())
        return;
    if (auto a = arranger_.recorded(steps_.arrangement(), arrangerNow()); a != nullptr)
    {
        const auto bars = std::lround(a->beats / 4);
        APP_LOG_INFO("arranger", "RECORDED %ld bars, %zu changes, %zu takes", bars, a->events.size(), a->takes.size());
        notify("ARRANGEMENT RECORDED, " + std::to_string(bars) + (bars == 1 ? " BAR" : " BARS"));
        // What the DJ put on the pads is in it now. One that still switches goes where it was asked to.
        const auto live = livePads();
        for (const auto& e : a->events)
            if (const auto i = static_cast<std::size_t>(e.pad); (live.settled & bitOf(i)) != 0)
            {
                arrangedTo_[i] = live.pads[i];
                arrangedPads_ |= bitOf(i);
            }
        arrange(std::move(a));
    }
    else
        notify("NOTHING PLAYED ON MAIN TO RECORD");
    arranger_.endRecording(engine_.sent());
}

void Home::stopArranger()
{
    endArrangement();
    arranger_.stop();
    dropMix("STOPPED, NO WAV");
}

void Home::touchArranger(int x, int y)
{
    using P = gui::home::ArrangerPart;
    const Arrangement* a = steps_.arrangement();
    switch (gui::home::arrangerPartAt(x, y))
    {
    case P::Record:
        recordArrangement();
        break;
    case P::Play:
        playArrangement();
        break;
    case P::Loop:
        if (a == nullptr)
            break;
        {
            auto next = std::make_shared<Arrangement>(*a);
            next->loop = ! next->loop;
            notify(next->loop ? "THE ARRANGEMENT LOOPS" : "THE ARRANGEMENT PLAYS ONCE");
            arrange(std::move(next));
        }
        break;
    case P::Clear: // an undo brings it back
        arranger_.drop(engine_.sent());
        dropMix("CLEARED, NO WAV");
        if (a != nullptr)
            arrange(nullptr);
        else
            break;
        notify("ARRANGEMENT CLEARED, NUDGE - BRINGS IT BACK");
        APP_LOG_INFO("arranger", "CLEARED");
        break;
    case P::Wav:
        writeArrangement();
        break;
    case P::None:
        if (const int pad = gui::home::arrangerLaneAt(view_.arranger, x, y); pad >= 0)
            selectTake(pad);
        break;
    }
}

void Home::fillArranger(const Arrangement* a, double nowMs)
{
    auto& v = view_.arranger;
    v.playing = arranger_.playing();
    v.wav = mix_.share();
    const bool recording = arranger_.recording();
    v.at = v.playing || recording ? arranger_.at(arrangerNow()) : 0;
    const bool refresh = recording && nowMs - lanesMs_ >= kLanesEveryMs;
    if (a == arranged_ && recording == v.recording && ! refresh)
        return;
    v.recording = recording;
    lanesMs_ = nowMs;
    const auto now = recording ? arranger_.recorded(a, arrangerNow()) : nullptr;
    fillLanes(v, now != nullptr ? *now : a != nullptr && ! recording ? *a : Arrangement{});
}
} // namespace app
