// The home screen's commands from panel events and the takes' snapshots, and the pads' page (app/HomeCommands.h,
// app/PadPage.h)
#include "app/HomeCommands.h"
#include "app/PadPage.h"
#include "app/RollBack.h"

#include <array>
#include <cstdio>

namespace
{
int failures = 0;
#define CHECK(x)                                                                                                       \
    do                                                                                                                 \
    {                                                                                                                  \
        if (! (x))                                                                                                     \
        {                                                                                                              \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #x);                                                   \
            ++failures;                                                                                                \
        }                                                                                                              \
    } while (false)

using app::HomeCommand;
using H = HomeCommand::Kind;
using K = hal::ControlEvent::Kind;
using hal::Control;

hal::ControlEvent ev(Control c, K k, int value = 0)
{
    hal::ControlEvent e;
    e.control = c;
    e.kind = k;
    e.value = static_cast<std::int16_t>(value);
    return e;
}

void panel()
{
    bool s = false; // SHIFT
    CHECK(app::homeCommand(ev(Control::Shift, K::Press), s).kind == H::Shift);
    CHECK(app::homeCommand(ev(Control::Shift, K::Release), s).value == 0);
    CHECK(app::homeCommand(ev(Control::Back, K::Press), s).kind == H::None); // BACK alone does nothing here
    CHECK(app::homeCommand(ev(Control::ExtNudgeDown, K::Press), s).kind == H::Undo);
    CHECK(app::homeCommand(ev(Control::UsbStop, K::Press), s).kind == H::UsbStop);
    CHECK(app::homeCommand(ev(Control::ExtNudgeUp, K::Press), s).kind == H::Redo);
    CHECK(app::homeCommand(ev(Control::Selector, K::Turn, -2), s).kind == H::Browse);
    const auto pad = app::homeCommand(ev(hal::pad(5), K::Press), s);
    CHECK(pad.kind == H::Pad && pad.value == 4);
    CHECK(app::homeCommand(ev(hal::pad(16), K::Release), s).kind == H::PadUp);
    const auto knob = app::homeCommand(ev(Control::Knob3, K::Turn, -1), s);
    CHECK(knob.kind == H::Knob && knob.knob == 3 && knob.value == -1);
    CHECK(app::homeCommand(ev(Control::Bar3, K::Press), s).value == 2);
    CHECK(app::homeCommand(ev(Control::Bar4, K::Press), s).value == 3);
    CHECK(app::homeCommand(ev(Control::Pattern, K::Press), s).kind == H::None);
    CHECK(app::homeCommand(ev(Control::Pattern, K::Press), true).kind == H::Arrange);
    CHECK(app::homeCommand(ev(Control::Rec, K::Press), s).kind == H::Rec);
    CHECK(app::homeCommand(ev(Control::Rec, K::Release), s).kind == H::RecUp);
    const auto step = app::homeCommand(ev(hal::step(3), K::Press), s); // a step key stores or arms its snapshot
    CHECK(step.kind == H::Step && step.value == 2);
    const auto up = app::homeCommand(ev(hal::step(3), K::Release), s);
    CHECK(up.kind == H::StepUp && up.value == 2);
    const auto letGo = app::homeCommand(ev(Control::ExtNudgeUp, K::Release), s); // SHIFT may go up first
    CHECK(letGo.kind == H::Nudge && letGo.value == 0);
    const auto fader = app::homeCommand(ev(Control::TempoFader, K::Value, 700), s);
    CHECK(fader.kind == H::TempoFader && fader.value == 700);
    CHECK(app::homeCommand(ev(Control::FxOn, K::Press), s).kind == H::FxOn);
    CHECK(app::homeCommand(ev(Control::FxOn, K::Release), s).kind == H::None);   // it stays on
    CHECK(app::homeCommand(ev(Control::FxSelect, K::Press), s).kind == H::None); // the FX page's, app/Navigator.cpp
    const auto amount = app::homeCommand(ev(Control::FxLevel, K::Value, 512), s);
    CHECK(amount.kind == H::FxLevel && amount.value == 512);
    CHECK(app::homeCommand(ev(Control::TempoRange, K::Press), s).kind == H::TempoRange);
    CHECK(app::homeCommand(ev(Control::TempoReset, K::Press), s).kind == H::TempoReset);
    CHECK(app::homeCommand(ev(Control::Sync, K::Press), s).kind == H::Sync);
    CHECK(app::homeCommand(ev(Control::Sync, K::Release), s).kind == H::None);
    CHECK(app::homeCommand(ev(Control::Master, K::Press), s).kind == H::Tap);
    CHECK(app::homeCommand(ev(Control::Master, K::Release), s).kind == H::None);
    // The strip is MAIN's effect
    const auto strip = app::homeCommand(ev(Control::Strip, K::Value, 90), s);
    CHECK(strip.kind == H::StripFx && strip.value == 90);
    CHECK(app::homeCommand(ev(Control::Strip, K::Release), s).kind == H::StripUp);
    CHECK(app::homeCommand(ev(Control::StripHold, K::Press), s).kind == H::StripHold);
    CHECK(app::homeCommand(ev(Control::PadModeHotSlice, K::Press), s).kind == H::None);
    CHECK(app::homeCommand(ev(Control::StripMode, K::Press), s).kind == H::Random);
    CHECK(app::homeCommand(ev(Control::StripMode, K::Release), s).kind == H::None);
    CHECK(app::homeCommand(ev(Control::Scene, K::Press), s).kind == H::Cue);
    CHECK(app::homeCommand(ev(Control::Scene, K::Release), s).kind == H::None);
    for (const auto key : {Control::PadModeMute, Control::PadModeTrack})
    {
        const auto pressed = app::homeCommand(ev(key, K::Press), s), let = app::homeCommand(ev(key, K::Release), s);
        CHECK(pressed.kind == H::Track && pressed.value == 1);
        CHECK(let.kind == H::Track && let.value == 0);
    }
    s = true;
    CHECK(app::homeCommand(ev(Control::Scene, K::Press), s).kind == H::CueDrop);
    CHECK(app::homeCommand(ev(Control::PadModeHotSlice, K::Press), s).kind == H::Vary);
    CHECK(app::homeCommand(ev(Control::StripMode, K::Press), s).kind == H::RandomBack);
    CHECK(app::homeCommand(ev(Control::Rec, K::Press), s).kind == H::RecRetro);
    CHECK(app::homeCommand(ev(Control::Back, K::Press), s).kind == H::Quit);
    CHECK(app::homeCommand(ev(Control::FxSelect, K::Press), s).kind == H::FxPick);
    const auto page = app::homeCommand(ev(Control::Bar4, K::Press), s);
    CHECK(page.kind == H::SnapshotPage && page.value == 3);
    const auto hold = app::homeCommand(ev(hal::step(16), K::Press), s); // SHIFT: stores over it or deletes it
    CHECK(hold.kind == H::StepHold && hold.value == 15);
    const auto nudge = app::homeCommand(ev(Control::ExtNudgeDown, K::Press), s); // SHIFT: the own clock's
    CHECK(nudge.kind == H::Nudge && nudge.value == -1);
    CHECK(app::homeCommand(ev(Control::ExtNudgeUp, K::Press), s).value == 1);
    CHECK(app::homeCommand(ev(Control::Selector, K::Turn, 1), s).kind == H::Browse); // SHIFT changes nothing
    const auto full = app::homeCommand(ev(Control::Strip, K::Value, 200), s);
    CHECK(full.kind == H::StripFx && full.value == 127);
    CHECK(app::homeCommand(ev(Control::Strip, K::Release), s).kind == H::StripUp);
}

// A pad press against the take the snapshot shows on it
void pads()
{
    using app::PadAct;
    using S = engine::TakeState;
    engine::TakeInfo t;                                     // as the snapshot shows it
    CHECK(app::padAct(t, false, false) == PadAct::Nothing); // performing: an empty pad does nothing
    CHECK(app::padAct(t, true, false) == PadAct::Record);
    CHECK(app::padAct(t, false, true) == PadAct::Nothing); // only SHIFT + REC reaches back there
    CHECK(app::padAct(t, true, true) == PadAct::Retro);
    CHECK(app::padAct(t, true, false, true) == PadAct::Keep); // bars chosen in SAMPLING
    CHECK(app::padAct(t, true, true, true) == PadAct::Retro);
    CHECK(app::tapAct(t) == PadAct::Nothing);
    t.state = S::Armed;
    CHECK(app::padAct(t, true, false) == PadAct::Cancel);
    CHECK(app::tapAct(t) == PadAct::Cancel);
    t.state = S::Playing;
    CHECK(app::padAct(t, false, false) == PadAct::Main);
    CHECK(app::padAct(t, true, false) == PadAct::Main); // SAMPLING plays a take too: only REC records over it
    CHECK(app::padAct(t, true, false, true) == PadAct::Main);
    CHECK(app::padAct(t, true, true) == PadAct::HoldToDelete);
    CHECK(app::tapAct(t) == PadAct::Nothing);
    CHECK(app::padAct(t, false, false, true) == PadAct::Main);
    CHECK(app::padAct(t, false, true) == PadAct::HoldToDelete);
    t.next = S::Recording;
    CHECK(app::padAct(t, true, false) == PadAct::CancelAgain);
    CHECK(app::tapAct(t) == PadAct::CancelAgain);
}

// REC held and a pad: it records there, whatever the pad holds
void recPads()
{
    using app::PadAct;
    using S = engine::TakeState;
    engine::TakeInfo t;
    CHECK(app::recPadAct(t, false, false) == PadAct::Record);
    CHECK(app::recPadAct(t, true, false) == PadAct::Retro);
    CHECK(app::recPadAct(t, false, true) == PadAct::Keep);
    t.state = S::Playing;
    CHECK(app::recPadAct(t, false, false) == PadAct::Again);
    CHECK(app::recPadAct(t, true, true) == PadAct::Retro); // SHIFT is the last bars, chosen ones or not
    CHECK(app::recPadAct(t, false, true) == PadAct::Keep);
    t.next = S::Armed;
    CHECK(app::recPadAct(t, false, false) == PadAct::CancelAgain);
    t.state = S::Recording;
    CHECK(app::recPadAct(t, true, false) == PadAct::Cancel);
}

void recKey()
{
    using Late = app::RecKey::Late;
    app::RecKey key;
    key.press(false, false, false);
    CHECK(key.down());
    CHECK(key.release(false, false) == Late::Arm); // no pad: the next free one records
    CHECK(! key.down() && key.release(false, false) == Late::None);
    key.press(false, false, false);
    key.pad();
    key.pad();                                      // a second pad records as well
    CHECK(key.release(false, false) == Late::None); // and no free one does
    key.press(false, false, true);
    CHECK(key.release(false, false) == Late::Cancel);
    key.press(false, false, true);
    key.pad();
    CHECK(key.release(false, false) == Late::None); // a pad was pressed: the take that records is left alone
    key.press(true, false, false);
    key.letGo();
    CHECK(! key.down() && key.release(false, false) == Late::None);
    // SHIFT, as REC was pressed or now
    CHECK(! key.retro(false) && key.retro(true));
    key.press(true, false, false);
    CHECK(key.retro(false));
    CHECK(key.release(false, false) == Late::Retro);
    CHECK(! key.retro(false));
    key.press(false, false, false);
    CHECK(! key.retro(false) && key.retro(true));
    CHECK(key.release(true, false) == Late::Retro);
    // Bars chosen in SAMPLING. Once they are gone, no others take their place
    key.press(false, true, false);
    CHECK(! key.gone(false, true) && key.release(false, true) == Late::Keep);
    key.press(false, true, false);
    CHECK(key.gone(false, false) && ! key.gone(true, false));
    CHECK(key.release(false, false) == Late::Gone);
    key.press(false, true, false);
    CHECK(key.release(true, false) == Late::Retro);
    key.press(false, false, false);
    CHECK(key.release(false, true) == Late::Keep); // chosen with REC down
}

void rollBack()
{
    app::RollBack<int> r;
    CHECK(! r.back(1));
    r.rolled(1, 2);
    r.rolled(2, 3);
    CHECK(! r.back(4)); // changed by hand since
    CHECK(r.back(3) == 1);
    CHECK(! r.back(1)); // once
    r.rolled(1, 2);
    r.rolled(5, 6); // rolled again after a change by hand
    CHECK(r.back(6) == 5);
}

void page()
{
    app::PadPage p;
    CHECK(p.slotOf(0) == 0 && p.slotOf(15) == 15 && p.slotOf(16) == -1 && p.slotOf(-1) == -1);
    CHECK(p.padOf(7) == 7 && p.padOf(16) == -1);
}
// REC: the first empty pad, then its cancel while it is armed or recording
void rec()
{
    using S = engine::TakeState;
    std::array<engine::TakeInfo, engine::kTakes> t{};
    const app::PadPage p;
    t[0].state = t[1].state = S::Playing;
    auto r = app::recAct(t, -1, p);
    CHECK(! r.cancel && r.slot == 2);
    t[2].state = S::Armed;
    r = app::recAct(t, 2, p);
    CHECK(r.cancel && r.slot == 2);
    t[2].state = S::Recording;
    CHECK(app::recAct(t, 2, p).cancel);
    t[2].state = S::Playing; // whole: the next press arms the next one
    r = app::recAct(t, 2, p);
    CHECK(! r.cancel && r.slot == 3);
    for (auto& x : t)
        x.state = S::Playing;
    CHECK(app::recAct(t, -1, p).slot == -1);
}
} // namespace

int main()
{
    panel();
    pads();
    recPads();
    recKey();
    rollBack();
    page();
    rec();
    if (failures == 0)
        std::printf("home commands: all passed\n");
    return failures == 0 ? 0 : 1;
}
