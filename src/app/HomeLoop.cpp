// Home's part of MAIN's loop, on view D. What a pad and a knob do is in app/LoopPads.h, and the
// loop itself in engine/Looper.h.
#include "app/Home.h"

#include "base/Log.h"
#include "engine/Engine.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace app
{
namespace
{
constexpr float kUnitsPerBeat = engine::kLoopUnitsPerBeat;

std::string lengthName(int units)
{
    if (units < engine::kLoopUnitsPerBeat)
        return "1/" + std::to_string(engine::kLoopUnitsPerBeat / std::max(units, 1)) + " BEAT";
    const int beats = units / engine::kLoopUnitsPerBeat;
    return std::to_string(beats) + (beats == 1 ? " BEAT" : " BEATS");
}
std::string beatName(int start) // counted from 1
{
    return std::to_string(1 + start / engine::kLoopUnitsPerBeat);
}
static_assert(gui::home::kLoopCells == engine::kLoopRoundBeats);
} // namespace

engine::LoopSpec Home::loopNow() const noexcept
{
    return static_cast<std::int32_t>(snap_.applied - loopAt_) < 0 ? loopSent_ : snap_.loop.asked();
}

bool Home::loopLeaves() const noexcept
{
    return static_cast<std::int32_t>(snap_.applied - loopAt_) < 0 ? loopLeavesSent_ : snap_.loopLeaves;
}

void Home::sendLoop(const engine::LoopSpec& to)
{
    if (to.on() && ! loopNow().on() && ! mainHeard())
    {
        loopPads_.cancel();
        notify("NOTHING ON MAIN TO LOOP");
        return;
    }
    engine::TakeCommand c;
    c.kind = engine::TakeCommand::Kind::Loop;
    c.loop = to;
    if (! engine_.send(c))
    {
        notify("TOO MANY PRESSES AT ONCE");
        return;
    }
    // Until the engine has it, a press that follows counts on this one. A loop that is heard goes on until its bar
    const auto before = loopNow();
    const bool wasLeaving = loopLeaves();
    loopLeavesSent_ = ! to.on() && before.on();
    loopSent_ = loopLeavesSent_ ? before : to;
    loopAt_ = engine_.sent();
    if (! to.on())
    {
        APP_LOG_INFO("takes", "LOOP off");
        return;
    }
    if (wasLeaving && to == before)
    {
        APP_LOG_INFO("takes", "LOOP kept");
        return;
    }
    APP_LOG_INFO("takes", "LOOP %s from %s", lengthName(to.length).c_str(), beatName(to.start).c_str());
}

void Home::loopPress(int beat)
{
    if (! loopNow().on() && ! mainHeard())
    {
        loopPads_.cancel();
        notify("NOTHING ON MAIN TO LOOP");
        return;
    }
    if (const auto to = loopPads_.press(beat, loopNow()))
        sendLoop(*to);
}

void Home::loopRelease(int beat)
{
    if (const auto to = loopPads_.release(beat, loopNow()); to && loopPage())
        sendLoop(*to);
}

void Home::exitLoop()
{
    loopPads_.cancel();
    if (loopNow().on())
        sendLoop(loopLeaves() ? loopNow() : engine::LoopSpec{});
}

// View D's knobs, for a loop that is on
void Home::editLoop(int knob, ParamEdit::Kind kind, int value)
{
    const auto now = loopNow();
    if (! now.on())
        return;
    const bool step = kind == ParamEdit::Kind::Step;
    auto to = now;
    if (knob == kLoopLengthKnob && step)
        to = loopLonger(to, value);
    else if (knob == kLoopLengthKnob)
        to = {engine::kLoopBarUnits, std::min(to.start, engine::kLoopRoundUnits - engine::kLoopBarUnits)};
    else if (knob == kLoopMoveKnob && step)
        to = loopMoved(to, value);
    else
        return;
    if (to != now)
        sendLoop(to);
}

void Home::fillLoopKnobs()
{
    const auto now = loopNow();
    auto& e = view_.encoders;
    e[kLoopLengthKnob - 1] = {"LENGTH", now.on() ? lengthName(now.length) : "-",
                              ! now.on() || now.length == engine::kLoopBarUnits};
    e[kLoopMoveKnob - 1] = {"MOVE", now.on() ? "FROM " + beatName(now.start) : "-", ! now.on()};
}

// Whether MAIN plays a take, so a loop has something to hold
bool Home::mainHeard() const noexcept
{
    if (view_.transport.state != gui::home::TransportView::State::Playing)
        return false;
    for (const auto& t : snap_.takes)
        if (t.state == engine::TakeState::Playing && t.onMain)
            return true;
    return false;
}

void Home::fillLoop()
{
    if (! loopPage()) // an IN waits for its OUT on view D alone
        loopPads_.cancel();
    using Cell = gui::home::LoopView::Cell;
    auto& v = view_.loop;
    const auto& in = snap_.loop;
    const auto& asked = in.asked();
    v.on = in.spec.on();
    v.waits = v.on && in.waits;
    v.changes = in.next.on();
    v.leaves = v.on && snap_.loopLeaves;
    v.beatsLeft = snap_.loopBeats;
    v.name = v.on ? lengthName(asked.length) : "";
    v.from = static_cast<float>(in.spec.start) / kUnitsPerBeat;
    v.to = static_cast<float>(in.spec.start + in.spec.length) / kUnitsPerBeat;
    v.askedFrom = static_cast<float>(asked.start) / kUnitsPerBeat;
    v.askedTo = static_cast<float>(asked.start + asked.length) / kUnitsPerBeat;
    v.heard = mainHeard();
    v.beat = in.beat;
    v.loopBeat = v.on && ! v.waits ? v.from + in.progress * (v.to - v.from) : -1;
    v.in = v.on ? loopPads_.held() : loopPads_.in();
    const LoopEnds ends = loopEnds(asked);
    for (int pad = 0; pad < gui::home::kLoopCells; ++pad)
        v.cells[static_cast<std::size_t>(pad)] = pad == v.in                                 ? Cell::In
                                                 : v.on && pad >= ends.in && pad <= ends.out ? Cell::Loop
                                                 : v.on || v.heard                           ? Cell::Ready
                                                                                             : Cell::Off;
}
} // namespace app
