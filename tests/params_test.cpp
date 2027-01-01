// The knobs' parameters (app/Params.h): each walked through its range, put back and turned finely, and the values
// as the encoder strip shows them.
#include "app/Params.h"

#include <algorithm>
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
    } while (0)

using app::ParamId;

// Every linear and list parameter: up to its top and down to its bottom a click at a time, never past them, back to
// its default, and its fine step with SHIFT
void walk()
{
    const app::ParamContext ctx{4, 24, 0, 4, 44100, {}};
    for (const auto& p : app::kParams)
    {
        if (p.id == ParamId::None || (p.stepper != app::Stepper::Linear && p.stepper != app::Stepper::List))
            continue;
        int v = app::resetParam(p.id, p.def);
        CHECK(v == p.def);
        for (int i = 0; i < 100000 && app::stepParam(p.id, v, 1, false, ctx) != v; ++i)
        {
            const int next = app::stepParam(p.id, v, 1, false, ctx);
            CHECK(next > v && next <= p.max);
            v = next;
        }
        CHECK(v == p.max || (p.stepper == app::Stepper::List && v == p.list.back()));
        CHECK(app::stepParam(p.id, v, 1, false, ctx) == v);
        for (int i = 0; i < 100000 && app::stepParam(p.id, v, -1, false, ctx) != v; ++i)
            v = app::stepParam(p.id, v, -1, false, ctx);
        CHECK(v == p.min || (p.stepper == app::Stepper::List && v == p.list.front()));
        if (p.stepper == app::Stepper::Linear)
        {
            const int from = std::min(p.def, p.max - p.fine);
            CHECK(app::stepParam(p.id, from, 1, true, ctx) == from + p.fine);
            CHECK(app::stepParam(p.id, from, -2, false, ctx) == std::max(from - 2 * p.step, p.min));
            CHECK(p.fine <= p.step);
        }
        else
            CHECK(app::stepParam(p.id, p.list.front(), 1, true, ctx) == p.list[1]); // no finer step
    }
}

// The pages' own steppers and the special cases
void specials()
{
    app::ParamContext ctx;
    ctx.pitchRange = 7;
    CHECK(app::stepParam(ParamId::Pitch, 0, 100, false, ctx) == 700); // kept to PITCH RANGE
    CHECK(app::stepParam(ParamId::Offset, 0, 2, false, ctx) == 10 &&
          app::stepParam(ParamId::Offset, 10, -3, true, ctx) == 7);
    CHECK(app::stepParam(ParamId::Offset, 498, 1, false, ctx) == 500);
    // LENGTH: from LOOP along the deck's loop, and LOOP again below 1 beat
    ctx.loopBeats = 8;
    CHECK(app::stepParam(ParamId::Length, 0, 1, false, ctx) == 16 &&
          app::stepParam(ParamId::Length, 1, -1, false, ctx) == 0);
    ctx.loopBeats = 0;
    ctx.lengthBeats = 2;
    CHECK(app::stepParam(ParamId::Length, 0, -1, false, ctx) == 1);
    CHECK(app::resetParam(ParamId::Length, 8) == 0 && app::resetParam(ParamId::Grid, 8) == 8 &&
          app::resetParam(ParamId::Offset, -20) == -20 && app::resetParam(ParamId::Input, 3) == 0);
    // POSITION speeds up a fast turn, the others never
    CHECK(app::accelerated(app::param(ParamId::Position), 1, 10) == 32 &&
          app::accelerated(app::param(ParamId::Position), 1, 500) == 1);
    CHECK(app::accelerated(app::param(ParamId::Level), 1, 10) == 1);
    // A take's warp: a reset puts it as the settings start new takes
    ctx.warp = {engine::Warp::Slice, 4, engine::SliceGap::PingPong};
    engine::TakeControls k;
    const auto turned = [&](ParamId id, int steps)
    { return app::editControl(k, {id, 0, app::ParamEdit::Kind::Step, steps, false}, ctx).warp; };
    CHECK(turned(ParamId::Warp, 3).mode == engine::Warp::Slice);
    CHECK(turned(ParamId::Marker, 1).markerQuarters == 4 && turned(ParamId::Marker, -5).markerQuarters == 1);
    CHECK(turned(ParamId::SliceGap, -1).gap == engine::SliceGap::Silence);
    for (const auto id : {ParamId::Warp, ParamId::Marker, ParamId::SliceGap})
        k = app::editControl(k, {id, 0, app::ParamEdit::Kind::Reset, 0, false}, ctx);
    CHECK(k.warp == ctx.warp);
    // STEP follows MARKER until it is turned to another size, and again once it is back there
    ctx.markerQuarters = k.warp.markerQuarters = 2;
    const auto step = [&](app::ParamEdit::Kind kind, int steps)
    { return k.stepQuarters = app::editControl(k, {ParamId::Step, 0, kind, steps, false}, ctx).stepQuarters; };
    CHECK(app::takeValue(k, ParamId::Step) == 0 && app::showParam(ParamId::Step, 0, ctx) == "1/2 BEAT");
    CHECK(step(app::ParamEdit::Kind::Step, -1) == 1 && app::showParam(ParamId::Step, 1, ctx) == "1/4 BEAT");
    k.warp.markerQuarters = 4;
    CHECK(k.stepSize() == 1);
    CHECK(step(app::ParamEdit::Kind::Reset, 0) == 0 && k.stepSize() == 4);
    CHECK(step(app::ParamEdit::Kind::Step, 1) == 0); // at the end of the list it moves nowhere
    // DISTURB: from the patterns to every slice, and back
    const auto disturbed = [&](app::ParamEdit::Kind kind, int steps)
    { return app::editControl(k, {ParamId::Disturb, 0, kind, steps, false}, ctx).groove; };
    k.groove = {{1, 0, 3, 0}, 4};
    CHECK((disturbed(app::ParamEdit::Kind::Step, 2) == engine::Groove{{1, 0, 3, 0}, 6}));
    CHECK(disturbed(app::ParamEdit::Kind::Step, -9).disturb == 0);
    CHECK(disturbed(app::ParamEdit::Kind::Step, 99).disturb == engine::kDisturbMax);
    CHECK(disturbed(app::ParamEdit::Kind::Reset, 0).disturb == 0);
    CHECK(app::takeValue(k, ParamId::Disturb) == 4 && app::showParam(ParamId::Disturb, 4, ctx) == "4");
    // VARY turns on at 16 bars, off below 8, and leaves the variation alone
    const auto vary = [&](std::uint8_t from, app::ParamEdit::Kind kind, int steps)
    {
        k.groove.varyBars = from;
        const auto g = app::editControl(k, {ParamId::Vary, 0, kind, steps, false}, ctx).groove;
        CHECK(g.pick == k.groove.pick && g.disturb == k.groove.disturb);
        return static_cast<int>(g.varyBars);
    };
    using Kind = app::ParamEdit::Kind;
    CHECK(vary(0, Kind::Step, 1) == engine::kVaryFirst && vary(0, Kind::Step, 2) == 32 && vary(0, Kind::Step, -1) == 0);
    CHECK(vary(16, Kind::Step, -1) == 8 && vary(8, Kind::Step, -1) == 0 && vary(32, Kind::Step, 5) == 32);
    CHECK(vary(16, Kind::Reset, 0) == 0);
    CHECK(app::showParam(ParamId::Vary, 0, ctx) == "OFF" && app::showParam(ParamId::Vary, 16, ctx) == "16 BARS");
    // The knobs map to their pages
    CHECK(app::knobParam(app::kSamplingKnobs, 4) == ParamId::Offset &&
          app::knobParam(app::kTakeKnobs, 6) == ParamId::Position);
    CHECK(app::knobParam(app::kSamplingKnobs, 5) == ParamId::None &&
          app::knobParam(app::kTakeKnobs, 7) == ParamId::None);
    for (int knob = 1; knob <= 3; ++knob) // the window changes the last ones only
        CHECK(app::knobParam(app::kWindowKnobs, knob) == app::knobParam(app::kSamplingKnobs, knob));
    CHECK(app::knobParam(app::kWindowKnobs, 5) == ParamId::Window &&
          app::knobParam(app::kWindowKnobs, 6) == ParamId::Jump);
    for (int knob = 1; knob <= 6; ++knob) // one on what played has both
        CHECK(app::knobParam(app::kPastKnobs, knob) ==
              app::knobParam(knob <= 4 ? app::kSamplingKnobs : app::kWindowKnobs, knob));
    CHECK(app::showBack(0) == "NOW" && app::showBack(4) == "-1 BAR" && app::showBack(8) == "-2 BARS" &&
          app::showBack(6) == "-1.2 BARS");
    for (int knob = 4; knob <= 6; ++knob) // START, LENGTH and POSITION stay under the same hand on each page
        CHECK(app::knobParam(app::kSliceKnobs, knob) == app::knobParam(app::kTakeKnobs, knob) &&
              app::knobParam(app::kGrooveKnobs, knob) == app::knobParam(app::kTakeKnobs, knob));
}

// The values as shown, the same as before the table
void shown()
{
    app::ParamContext ctx;
    ctx.beats = 8;
    CHECK(app::showParam(ParamId::Input, 0, ctx) == "MASTER" && app::showParam(ParamId::Input, 2, ctx) == "DECK 2");
    CHECK(app::showParam(ParamId::Input, gui::home::kInputLine, ctx) == "LINE IN" &&
          app::showParam(ParamId::Input, gui::home::kInputMain, ctx) == "MAIN" &&
          app::showParam(ParamId::Input, gui::home::kInputTake + 2, ctx) == "TAKE 3");
    CHECK(app::showParam(ParamId::Offset, 0, ctx) == "+0 MS" && app::showParam(ParamId::Offset, -12, ctx) == "-12 MS");
    CHECK(app::showParam(ParamId::Window, 0, ctx) == "BAR 1" && app::showParam(ParamId::Window, 128, ctx) == "BAR 33" &&
          app::showParam(ParamId::Window, 5, ctx) == "BAR 2.2" &&
          app::showParam(ParamId::Window, -2, ctx) == "BAR 0.3");
    CHECK(app::showParam(ParamId::Jump, app::param(ParamId::Jump).def, ctx) == "32");
    CHECK(app::showParam(ParamId::Level, engine::kLevelOff, ctx) == "OFF");
    CHECK(app::showParam(ParamId::Level, 0, ctx) == "0 DB" && app::showParam(ParamId::Level, -60, ctx) == "-6 DB" &&
          app::showParam(ParamId::Level, 15, ctx) == "+1.5 DB");
    CHECK(app::showParam(ParamId::Pitch, 0, ctx) == "0 ST" && app::showParam(ParamId::Pitch, 300, ctx) == "+3 ST" &&
          app::showParam(ParamId::Pitch, -125, ctx) == "-1.25 ST");
    CHECK(app::showParam(ParamId::Warp, 1, ctx) == "SLICE" && app::showParam(ParamId::SliceGap, 2, ctx) == "PING-PONG");
    CHECK(app::showParam(ParamId::Marker, 1, ctx) == "1/4 BEAT" && app::showParam(ParamId::Marker, 4, ctx) == "1 BEAT");
    CHECK(app::showParam(ParamId::Filter, 0, ctx) == "FLAT" && app::showParam(ParamId::Filter, -4, ctx) == "LP 4");
    CHECK(app::showParam(ParamId::Position, 0, ctx) == "0 MS" &&
          app::showParam(ParamId::Position, 441, ctx) == "+10.0 MS");
    CHECK(app::showParam(ParamId::Start, 0, ctx) == gui::home::beatsText(1));
    CHECK(app::showParam(ParamId::Loop, 0, ctx) == gui::home::beatsText(8) &&
          app::showParam(ParamId::Loop, 2, ctx) == gui::home::beatsText(0.5f));
    ctx.loopBeats = 16;
    CHECK(app::showParam(ParamId::Length, 0, ctx) == "LOOP " + gui::home::beatsText(16));
    const auto e = app::encoderView(ParamId::Grid, 4, ctx, 4);
    CHECK(e.name == "GRID" && e.dim); // dim where a reset puts it: the settings' start
    CHECK(! app::encoderView(ParamId::Grid, 4, ctx, 8).dim && app::encoderView(ParamId::Grid, 8, ctx, 8).dim);
    CHECK(app::encoderView(ParamId::Offset, -20, ctx, -20).dim && ! app::encoderView(ParamId::Offset, 0, ctx, -20).dim);
    CHECK(app::encoderView(ParamId::Level, 0, ctx).dim && ! app::encoderView(ParamId::Level, 10, ctx).dim);
}
// A stem's knob goes down to off and up from there. A tap switches it and keeps its level.
void stemLevels()
{
    const app::ParamContext ctx;
    const auto vocals = [&](engine::TakeControls k, app::ParamEdit::Kind kind, int value = 0)
    { return app::editControl(k, {ParamId::StemVocals, 0, kind, value, false}, ctx); };
    using Kind = app::ParamEdit::Kind;
    const engine::TakeControls rest;
    constexpr engine::StemMask kOthers = 0b1011;
    CHECK(vocals(rest, Kind::Step, 1) == rest); // full is the most
    constexpr engine::StemLevels kLower{0, 0, -60, 0};
    const auto lower = vocals(rest, Kind::Step, -3);
    CHECK(lower.stems == engine::kAllStems && lower.stemLevels == kLower);
    const auto muted = vocals(lower, Kind::Reset);
    CHECK(muted.stems == kOthers && muted.stemLevels == lower.stemLevels);
    CHECK(app::takeValue(muted, ParamId::StemVocals) == engine::kLevelOff);
    CHECK(app::showParam(ParamId::StemVocals, engine::kLevelOff, ctx) == "OFF");
    CHECK(vocals(muted, Kind::Reset) == lower);
    CHECK(vocals(muted, Kind::Step, -1) == muted); // it is off already, and its level stays
    const auto raised = vocals(muted, Kind::Step, 1);
    CHECK(raised.stems == engine::kAllStems && raised.stemLevels[2] == engine::kLevelOff + 20);
    const auto off = vocals(rest, Kind::Step, -50);
    CHECK(off.stems == kOthers && off.stemLevels == engine::StemLevels{} && vocals(off, Kind::Reset) == rest);
    CHECK(app::stemOf(ParamId::StemOther) == 3 && app::stemOf(ParamId::Vary) == -1);
}
} // namespace

int main()
{
    walk();
    specials();
    shown();
    stemLevels();
    if (failures == 0)
        std::printf("params: all passed\n");
    return failures == 0 ? 0 : 1;
}
