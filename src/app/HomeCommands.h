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
#include <utility>

namespace app
{
// A panel event as a command of the home screen
struct HomeCommand
{
    enum class Kind : std::uint8_t
    {
        None,
        Shift,        // value: 1 down, 0 up
        Quit,         // SHIFT + BACK
        Undo,         // NUDGE -
        Redo,         // NUDGE +
        Browse,       // the browse knob: value, the clicks
        BrowsePush,   // the browse knob pushed
        Layout,       // BAR 1 to 4: value 0 to 3, the last with no layout. On the FX page, its effect
        SnapshotPage, // SHIFT + BAR 1 to 4: value 0 to 3
        Arrange,      // SHIFT + PATTERN. PATTERN alone is the Navigator's
        Sampling,     // the SAMPLING key
        Play,
        Stop,
        Cue,        // SCENE
        CueDrop,    // SHIFT + SCENE: back to what MAIN plays
        Track,      // MUTE, or TRACK where there is one: value 1 down, 0 up
        StripFx,    // the strip: value 0 to 127, how much of MAIN's effect
        StripUp,    // the finger off the strip
        StripHold,  // STRIP HOLD
        Pad,        // value: the pad, 0 to 15
        PadUp,      // value: the pad, 0 to 15
        Knob,       // knob 1 to 6 turned by value clicks
        Rec,        // REC
        RecRetro,   // SHIFT + REC
        RecUp,      // REC let go
        Vary,       // SHIFT + HOT SLICE
        Random,     // MODE: something else at random, on the pages that say so
        RandomBack, // SHIFT + MODE: what was there before
        Step,       // a step key: value, its place on the page, 0 to 15
        StepHold,   // SHIFT + a step key: value, the same
        StepUp,     // a step key let go: value, the same
        TempoFader, // the tempo fader: value, 0 to 1023
        TempoRange, // RANGE
        TempoReset, // RESET
        Sync,       // SYNC
        Tap,        // MASTER: a tap of the own clock's tempo
        UsbStop,    // USB STOP
        Nudge,      // SHIFT + NUDGE: value 1 (+) or -1 (-) while held, 0 once let go
        FxOn,       // FX ON
        FxPick,     // SHIFT + FX: MAIN's next effect
        FxLevel,    // FX LEVEL: value, 0 to 1023
    };
    Kind kind = Kind::None;
    int value = 0;
    int knob = 0;
};

inline HomeCommand homeCommand(const hal::ControlEvent& e, bool shift) noexcept
{
    using K = hal::ControlEvent::Kind;
    using C = hal::Control;
    using H = HomeCommand::Kind;
    const bool press = e.kind == K::Press;
    if (e.control == C::Shift && (press || e.kind == K::Release))
        return {H::Shift, press ? 1 : 0};
    if (e.control == C::Back && press && shift)
        return {H::Quit};
    if (e.control == C::ExtNudgeDown || e.control == C::ExtNudgeUp)
    {
        const bool up = e.control == C::ExtNudgeUp;
        if (press)
            return shift ? HomeCommand{H::Nudge, up ? 1 : -1} : HomeCommand{up ? H::Redo : H::Undo};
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
    if (e.control == C::Master && press)
        return {H::Tap};
    if (e.control == C::UsbStop && press)
        return {H::UsbStop};
    if (e.control == C::FxOn && press)
        return {H::FxOn};
    if (e.control == C::FxSelect && press && shift)
        return {H::FxPick};
    if (e.control == C::FxLevel && e.kind == K::Value)
        return {H::FxLevel, static_cast<int>(e.value)};
    if (e.control == C::Selector && e.kind == K::Turn)
        return {H::Browse, static_cast<int>(e.value)};
    if (e.control == C::SelectorPush && press)
        return {H::BrowsePush};
    if (e.control == C::Pattern && press && shift)
        return {H::Arrange};
    if ((e.control == C::Bar1 || e.control == C::Bar2 || e.control == C::Bar3 || e.control == C::Bar4) && press)
        return {shift ? H::SnapshotPage : H::Layout, static_cast<int>(e.control) - static_cast<int>(C::Bar1)};
    if (e.control == C::LiveSampling && press)
        return {H::Sampling};
    if (e.control == C::Play && press)
        return {H::Play};
    if (e.control == C::Stop && press)
        return {H::Stop};
    if (e.control == C::Strip && (e.kind == K::Touch || e.kind == K::Value))
        return {H::StripFx, std::clamp(static_cast<int>(e.value), 0, 127)};
    if (e.control == C::Strip && e.kind == K::Release)
        return {H::StripUp};
    if (e.control == C::StripHold && press)
        return {H::StripHold};
    if (e.control == C::Scene && press)
        return {shift ? H::CueDrop : H::Cue};
    if ((e.control == C::PadModeMute || e.control == C::PadModeTrack) && (press || e.kind == K::Release))
        return {H::Track, press ? 1 : 0};
    if (e.control == C::PadModeHotSlice && press && shift)
        return {H::Vary};
    if (e.control == C::StripMode && press)
        return {shift ? H::RandomBack : H::Random};
    if (hal::isPad(e.control) && press)
        return {H::Pad, hal::indexOf(e.control) - 1};
    if (hal::isPad(e.control) && e.kind == K::Release)
        return {H::PadUp, hal::indexOf(e.control) - 1};
    if (e.control == C::Rec && press)
        return {shift ? H::RecRetro : H::Rec};
    if (e.control == C::Rec && e.kind == K::Release)
        return {H::RecUp};
    if (hal::isStep(e.control) && press)
        return {shift ? H::StepHold : H::Step, hal::indexOf(e.control) - 1};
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
    HoldToDelete, // SHIFT on a take: held for a second, it is deleted. A tap in SAMPLING is tapAct
    Again,        // REC held, on a take: a new take of it, which replaces it once whole
    CancelAgain,  // a take whose new take is armed or recording: that one is dropped
    Record,       // an empty pad in SAMPLING, or with REC held: armed for the next boundary
    Retro,        // the same with SHIFT: cut from what already played
    Main,         // a playing take: on or off MAIN on the next bar
    Cancel,       // an armed or recording take: dropped
    Keep,         // the same with bars chosen in SAMPLING: they are its take
};

// A pad pressed to record on it, whatever it holds: with REC held, or a free one in SAMPLING
inline PadAct recPadAct(const engine::TakeInfo& take, bool retro, bool barsChosen) noexcept
{
    using S = engine::TakeState;
    if (take.state != S::Empty && take.state != S::Playing)
        return PadAct::Cancel;
    if (take.next != S::Empty)
        return PadAct::CancelAgain;
    if (retro)
        return PadAct::Retro;
    return barsChosen ? PadAct::Keep : take.state == S::Empty ? PadAct::Record : PadAct::Again;
}

inline PadAct padAct(const engine::TakeInfo& take, bool sampling, bool shift, bool barsChosen = false) noexcept
{
    using S = engine::TakeState;
    if (take.state == S::Empty)
        return sampling ? recPadAct(take, shift, barsChosen) : PadAct::Nothing;
    if (shift)
        return PadAct::HoldToDelete;
    if (take.state != S::Playing)
        return PadAct::Cancel;
    return sampling && take.next != S::Empty ? PadAct::CancelAgain : PadAct::Main;
}

// SHIFT and a pad let go before the hold that deletes its take, in SAMPLING: what waits or records on it is dropped
inline PadAct tapAct(const engine::TakeInfo& take) noexcept
{
    using S = engine::TakeState;
    if (take.state == S::Empty)
        return PadAct::Nothing;
    if (take.state != S::Playing)
        return PadAct::Cancel;
    return take.next != S::Empty ? PadAct::CancelAgain : PadAct::Nothing;
}

// REC: the take it armed is cancelled while it is armed or recording, over another one too. Else the first empty pad of
// the page is armed.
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
    if (armed >= 0 && armed < count)
        if (const S next = takes[static_cast<std::size_t>(armed)].next;
            at(armed) == S::Armed || at(armed) == S::Recording || next == S::Armed || next == S::Recording)
            return {true, armed};
    for (int pad = 0; pad < kPadsPerPage; ++pad)
        if (const int slot = page.slotOf(pad); slot >= 0 && slot < count && at(slot) == S::Empty)
            return {false, slot};
    return {};
}

// REC held: a pad pressed meanwhile takes the recording. What REC does alone waits for it to be let go without one.
class RecKey
{
public:
    enum class Late : std::uint8_t
    {
        None,
        Arm,    // the next bars, on the next free pad
        Retro,  // the bars that just played
        Keep,   // the ones chosen in SAMPLING
        Gone,   // they were chosen when REC was pressed and no longer are: nothing else takes their place
        Cancel, // the take REC armed is dropped
    };

    // `retro`: with SHIFT. `chosen`: bars are chosen in SAMPLING. `cancels`: it is there to drop the take REC armed
    void press(bool retro, bool chosen, bool cancels) noexcept { *this = {true, retro, chosen, cancels, false}; }
    bool down() const noexcept { return down_; }
    // The last bars, with SHIFT now or as REC was pressed: what shows and what records ask here
    bool retro(bool shift) const noexcept { return shift || (down_ && retro_); }
    bool gone(bool shift, bool chosen) const noexcept { return down_ && chosen_ && ! chosen && ! retro(shift); }
    void pad() noexcept { padTook_ = true; } // a pad takes the recording
    // REC let go: what is still to do
    Late release(bool shift, bool chosen) noexcept
    {
        const RecKey was = std::exchange(*this, {});
        if (! was.down_ || was.padTook_)
            return Late::None;
        if (was.cancels_)
            return Late::Cancel;
        if (was.retro(shift))
            return Late::Retro;
        if (was.gone(shift, chosen))
            return Late::Gone;
        return chosen ? Late::Keep : Late::Arm;
    }
    void letGo() noexcept { *this = {}; } // its release was lost

    RecKey() = default;

private:
    RecKey(bool down, bool retro, bool chosen, bool cancels, bool padTook) noexcept
        : down_(down), retro_(retro), chosen_(chosen), cancels_(cancels), padTook_(padTook)
    {
    }
    bool down_ = false, retro_ = false, chosen_ = false, cancels_ = false, padTook_ = false;
};
} // namespace app
