// What the home screen's panel events and pad presses mean, apart from carrying them out: Home asks here, then acts.
// Plain code with no Link, engine or renderer, tested on the host with panel events and the takes' snapshots
// (tests/home_commands_test.cpp).
#pragma once

#include "app/Modes.h"
#include "app/PadPage.h"
#include "engine/Takes.h"
#include "hal/Controls.h"

#include <algorithm>
#include <span>

namespace app
{
// A panel event as a command of the home screen
struct HomeCommand
{
    enum class Kind : std::uint8_t
    {
        None,
        Shift,      // value: 1 down, 0 up
        Quit,       // SHIFT + BACK
        Undo,       // NUDGE -
        Redo,       // NUDGE +
        Zoom,       // SHIFT + the browse knob: value, the clicks, in when negative
        Browse,     // the browse knob: value, the clicks
        BrowsePush, // the browse knob pushed
        Layout,     // BAR 1 to 3: value 0 to 2
        Sampling,   // LIVE SAMPLING
        Play,
        Stop,
        PhonesMix,  // the strip on the PHONES page or with SHIFT: value 0 (MAIN) to 127 (the cue)
        PhonesPage, // PAD MODE MUTE
        Pad,        // value: the pad, 0 to 15
        PadUp,      // value: the pad, 0 to 15
        PadSelect,  // a pad while pads only select: value, the pad, 0 to 15
        SelectOnly, // PAD MODE SCALE: pads only select, or act again
        Knob,       // knob 1 to 6 turned by value clicks
        Rec,        // REC
        Step,       // a step key: value, the snapshot, 0 to 15
        StepHold,   // SHIFT + a step key: value, the snapshot
        StepUp,     // a step key let go: value, the snapshot
        TempoFader, // the tempo fader: value, 0 to 1023
        TempoRange, // RANGE
        TempoReset, // RESET
        Sync,       // SYNC
        Nudge,      // SHIFT + NUDGE: value 1 (+) or -1 (-) while held, 0 once let go
        FxOn,       // FX ON
        FxPick,     // SHIFT + FX: MAIN's next effect
        FxLevel,    // FX LEVEL: value, 0 to 1023
    };
    Kind kind = Kind::None;
    int value = 0;
    int knob = 0;
};

// What decides an event's meaning beyond the event itself
struct HomeCommandState
{
    bool shift = false;
    bool phonesPage = false;
    bool selectOnly = false;
};

inline HomeCommand homeCommand(const hal::ControlEvent& e, const HomeCommandState& s) noexcept
{
    using K = hal::ControlEvent::Kind;
    using C = hal::Control;
    using H = HomeCommand::Kind;
    const bool press = e.kind == K::Press;
    if (e.control == C::Shift && (press || e.kind == K::Release))
        return {H::Shift, press ? 1 : 0};
    if (e.control == C::Back && press && s.shift)
        return {H::Quit};
    if (e.control == C::ExtNudgeDown || e.control == C::ExtNudgeUp)
    {
        const bool up = e.control == C::ExtNudgeUp;
        if (press)
            return s.shift ? HomeCommand{H::Nudge, up ? 1 : -1} : HomeCommand{up ? H::Redo : H::Undo};
        if (e.kind == K::Release) // whichever goes up first, SHIFT or NUDGE
            return {H::Nudge, 0};
    }
    if (e.control == C::TempoFader && e.kind == K::Value)
        return {H::TempoFader, static_cast<int>(e.value)};
    if (e.control == C::TempoRange && press)
        return {H::TempoRange};
    if (e.control == C::TempoReset && press)
        return {H::TempoReset};
    if (e.control == C::Sync && press)
        return {H::Sync};
    if (e.control == C::FxOn && press)
        return {H::FxOn};
    if (e.control == C::FxSelect && press && s.shift)
        return {H::FxPick};
    if (e.control == C::FxLevel && e.kind == K::Value)
        return {H::FxLevel, static_cast<int>(e.value)};
    if (e.control == C::Selector && e.kind == K::Turn)
        return {s.shift ? H::Zoom : H::Browse, static_cast<int>(e.value)};
    if (e.control == C::SelectorPush && press)
        return {H::BrowsePush};
    if ((e.control == C::Bar1 || e.control == C::Bar2 || e.control == C::Bar3) && press)
        return {H::Layout, static_cast<int>(e.control) - static_cast<int>(C::Bar1)};
    if (e.control == C::LiveSampling && press)
        return {H::Sampling};
    if (e.control == C::Play && press)
        return {H::Play};
    if (e.control == C::Stop && press)
        return {H::Stop};
    if (e.control == C::Strip && (e.kind == K::Touch || e.kind == K::Value) && (s.phonesPage || s.shift))
        return {H::PhonesMix, std::clamp(static_cast<int>(e.value), 0, 127)};
    if (e.control == C::PadModeMute && press)
        return {H::PhonesPage};
    if (e.control == C::PadModeScale && press)
        return {H::SelectOnly};
    if (hal::isPad(e.control) && press)
        return {s.selectOnly ? H::PadSelect : H::Pad, hal::indexOf(e.control) - 1};
    if (hal::isPad(e.control) && e.kind == K::Release)
        return {H::PadUp, hal::indexOf(e.control) - 1};
    if (e.control == C::Rec && press)
        return {H::Rec};
    if (hal::isStep(e.control) && press)
        return {s.shift ? H::StepHold : H::Step, hal::indexOf(e.control) - 1};
    if (hal::isStep(e.control) && e.kind == K::Release)
        return {H::StepUp, hal::indexOf(e.control) - 1};
    if (hal::isKnob(e.control) && e.kind == K::Turn)
        return {H::Knob, static_cast<int>(e.value), hal::indexOf(e.control)};
    return {};
}

// What a pad press does to the take on it
enum class PadAct : std::uint8_t
{
    Nothing,
    HoldToDelete, // SHIFT on a take: held for a second, it is deleted
    Phones,       // the PHONES page: in or out of the headphones
    Again,        // SAMPLING on a playing take: a new take of it, which replaces it once whole
    CancelAgain,  // the same while that new take is armed or recording: dropped
    Record,       // an empty pad in SAMPLING: armed for the next boundary
    Retro,        // SHIFT on an empty pad: cut from what already played
    Main,         // a playing take: on or off MAIN on the next bar
    Cancel,       // an armed or recording take: dropped
};

inline PadAct padAct(const engine::TakeInfo& take, bool sampling, bool shift, bool phonesPage) noexcept
{
    using S = engine::TakeState;
    if (take.state != S::Empty && shift)
        return PadAct::HoldToDelete;
    if (phonesPage)
        return take.state == S::Playing ? PadAct::Phones : PadAct::Nothing;
    if (take.state == S::Playing && sampling)
        return take.next != S::Empty ? PadAct::CancelAgain : PadAct::Again;
    if (take.state == S::Empty)
        switch (emptyPad(sampling, shift))
        {
        case EmptyPad::Nothing:
            return PadAct::Nothing;
        case EmptyPad::Retro:
            return PadAct::Retro;
        default:
            return PadAct::Record;
        }
    return take.state == S::Playing ? PadAct::Main : PadAct::Cancel;
}

// REC: the take it armed is cancelled while it is armed or recording. Else the first empty pad of the page is armed.
struct RecAct
{
    bool cancel = false;
    int slot = -1; // -1: no pad is empty
};

inline RecAct recAct(std::span<const engine::TakeInfo> takes, int armed, const PadPage& page) noexcept
{
    using S = engine::TakeState;
    const auto at = [&](int slot) { return takes[static_cast<std::size_t>(slot)].state; };
    const int count = static_cast<int>(takes.size());
    if (armed >= 0 && armed < count && (at(armed) == S::Armed || at(armed) == S::Recording))
        return {true, armed};
    for (int pad = 0; pad < kPadsPerPage; ++pad)
        if (const int slot = page.slotOf(pad); slot >= 0 && slot < count && at(slot) == S::Empty)
            return {false, slot};
    return {};
}
} // namespace app
