// Home's part of MAIN's loop: its page on MODE and SHIFT + MODE. What a pad and a knob do is in app/LoopPads.h, and the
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
    char text[16];
    std::snprintf(text, sizeof text, "%g", 1.0 + start / static_cast<double>(engine::kLoopUnitsPerBeat));
    return text;
}
static_assert(gui::home::kLoopCells == engine::kLoopRoundBeats);
} // namespace

engine::LoopSpec Home::loopNow() const noexcept
{
    return static_cast<std::int32_t>(snap_.applied - loopAt_) < 0 ? loopSent_ : snap_.loop.spec;
}

void Home::sendLoop(const engine::LoopSpec& to, bool last)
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
    c.loopLast = last;
    if (! engine_.send(c))
    {
        notify("TOO MANY PRESSES AT ONCE");
        return;
    }
    // Until the engine has it, a press that follows counts on this one
    loopSent_ = to;
    loopAt_ = engine_.sent();
    if (! to.on())
    {
        APP_LOG_INFO("takes", "LOOP off");
        return;
    }
    loopLength_ = to.length;
    if (last)
        APP_LOG_INFO("takes", "LOOP the last %s", lengthName(to.length).c_str());
    else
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

void Home::exitLoop()
{
    loopPads_.cancel();
    if (loopNow().on())
        sendLoop({});
}

void Home::toggleLoop()
{
    if (loopNow().on())
        return exitLoop();
    loopPads_.cancel();
    sendLoop({loopLength_, 0}, true);
}

// The LOOP page's knobs. LENGTH with no loop is what SHIFT + MODE loops
void Home::editLoop(int knob, ParamEdit::Kind kind, int value, bool fine)
{
    const auto now = loopNow();
    const bool step = kind == ParamEdit::Kind::Step;
    auto to = now.on() ? now : engine::LoopSpec{loopLength_, 0};
    if (knob == kLoopLengthKnob && step)
        to = loopLonger(to, value);
    else if (knob == kLoopLengthKnob)
        to = {engine::kLoopBarUnits, std::min(to.start, engine::kLoopRoundUnits - engine::kLoopBarUnits)};
    else if (knob != kLoopMoveKnob || ! now.on())
        return;
    else if (step)
        to = loopMoved(to, value, fine);
    else // back on its beat
        to.start -= to.start % engine::kLoopUnitsPerBeat;
    if (! now.on())
        loopLength_ = to.length;
    else if (to != now)
        sendLoop(to);
}

void Home::fillLoopKnobs()
{
    const auto now = loopNow();
    const int length = now.on() ? now.length : loopLength_;
    auto& e = view_.encoders;
    e[kLoopLengthKnob - 1] = {"LENGTH", lengthName(length), length == engine::kLoopBarUnits};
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
    if (! loopPage()) // an IN waits for its OUT on the page alone
        loopPads_.cancel();
    using Cell = gui::home::LoopView::Cell;
    auto& v = view_.loop;
    const auto& in = snap_.loop;
    v.on = in.spec.on();
    v.waits = v.on && in.waits;
    v.name = v.on ? lengthName(in.spec.length) : "";
    v.from = static_cast<float>(in.spec.start) / kUnitsPerBeat;
    v.to = static_cast<float>(in.spec.start + in.spec.length) / kUnitsPerBeat;
    v.heard = mainHeard();
    v.beat = in.beat;
    v.loopBeat = v.on && ! v.waits ? v.from + in.progress * (v.to - v.from) : -1;
    v.in = v.on ? -1 : loopPads_.in();
    const LoopEnds ends = loopEnds(in.spec);
    for (int pad = 0; pad < gui::home::kLoopCells; ++pad)
        v.cells[static_cast<std::size_t>(pad)] = v.on && pad >= ends.in && pad <= ends.out ? Cell::Loop
                                                 : pad == v.in                             ? Cell::In
                                                 : v.on || v.heard                         ? Cell::Ready
                                                                                           : Cell::Off;
}
} // namespace app
