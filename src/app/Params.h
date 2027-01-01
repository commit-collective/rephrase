// The knobs' parameters, one descriptor each: name, unit, range, default, step, fine step, acceleration and how the
// value is shown. Stepping, putting back, fine control and the encoder strip's labels all read this table. The pages
// map their knobs to parameter ids. Every change of a parameter is one ParamEdit, keyed by parameter and target: a
// knob's turn, a tap on its label, a value set outright by a setting or MIDI. It lives on the UI side: the engine gets
// values and keeps its own limits (engine/TakeVoice.h), which the table takes as its ranges. Plain code, tested on the
// host (tests/params_test.cpp).
#pragma once

#include "engine/TakeVoice.h"
#include "gui/screens/home/HomeView.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <span>
#include <string>
#include <string_view>

namespace app
{
enum class ParamId : std::uint8_t
{
    None,
    // SAMPLING: the takes to come
    Input,  // what takes are cut from: 0 MASTER, decks 1 to 4, or from kInputLine up (HomeView.h)
    Length, // beats, 0 LOOP: the deck's loop sets it
    Grid,   // beats
    Offset, // ms
    Window, // where the window on a track starts, in beats after its first bar (DirectWindow)
    Jump,   // beats a click moves that window by
    // Performing: the selected take's own (engine::TakeControls)
    Level,    // tenths of a dB
    Pitch,    // cents
    Filter,   // steps, low-pass below 0, high-pass above
    Start,    // sixteenths of a beat, in slices of the loop
    Loop,     // quarter beats, 0 all of the take
    Position, // frames
    // SLICE and HOT SLICE: the selected take's warp (engine::TakeWarp) and its groove
    Warp,     // engine::Warp
    Marker,   // quarter beats
    Step,     // quarter beats, 0 as long as MARKER
    SliceGap, // engine::SliceGap
    Disturb,  // how far its groove is from its patterns (engine::Groove)
    Vary,     // bars between a groove and a variation of it (engine::Groove)
    // The stem page: the level of each of the selected take's stems, in engine::Stem's order
    StemDrums,
    StemBass,
    StemVocals,
    StemOther,
    Count,
};

// How a turn moves a value. Linear: by step, or fine step with SHIFT. List: along a list of values. The others are the
// page's own: the decks present, the window's place in its track, the loop's slices, a halving LENGTH and a LENGTH that
// falls back to the deck's loop.
enum class Stepper : std::uint8_t
{
    Linear,
    List,
    Decks,
    Place,
    Slices,
    Halving,
    ListOrLoop,
};

// How a value is shown on the encoder strip
enum class Show : std::uint8_t
{
    Deck,      // MASTER, DECK n, MAIN or TAKE n
    Beats,     // beats, LOOP n when the deck's loop sets it
    Ms,        // +n MS
    Db,        // OFF, 0 DB, +n DB or +n.n DB
    Semitones, // 0 ST, +n ST or +n.nn ST
    Filter,    // FLAT, LP n or HP n
    StartBeat, // the beat the loop starts on
    Quarters,  // the loop's beats, all of the take at 0
    FramesMs,  // frames shown in ms
    Warp,      // REPITCH or SLICE
    Marker,    // a part of a beat
    Step,      // the same, the take's MARKER at 0
    Gap,       // SILENCE, LOOP or PING-PONG
    Count,     // the number itself
    Bars,      // n BARS, OFF at 0
    Place,     // BAR n of a track, or BAR n.b on another beat than its first
};

// The names of WARP and SLICE GAP, in their enums' order, for the strip and the settings
inline constexpr const char* kWarpNames[] = {"REPITCH", "SLICE"};
inline constexpr const char* kGapNames[] = {"SILENCE", "LOOP", "PING-PONG"};

inline constexpr int kLengthBeats[] = {1, 2, 4, 8, 16, 32};
inline constexpr int kGridBeats[] = {1, 2, 4, 8, 16};

// The stem a parameter is the level of, -1 for the others
inline constexpr int stemOf(ParamId id) noexcept
{
    const int s = static_cast<int>(id) - static_cast<int>(ParamId::StemDrums);
    return s >= 0 && s < engine::kStems ? s : -1;
}

struct Param
{
    ParamId id = ParamId::None;
    std::string_view name, unit;
    int min = 0, max = 0, def = 0;
    int step = 1, fine = 1;   // a click, and a click with SHIFT: the same where there is no finer step
    bool accelerates = false; // more a click the faster it turns
    Stepper stepper = Stepper::Linear;
    std::span<const int> list; // for List and ListOrLoop
    Show show = Show::Ms;
    bool dims = true; // shown dim at its default
};

// A stem's level: a turn of the knob takes it from full to off
inline constexpr Param stemLevelParam(ParamId id, std::string_view name) noexcept
{
    return {id, name,    "0.1 dB", engine::kLevelOff, engine::kStemLevelMax, 0, 20, 5, false, Stepper::Linear,
            {}, Show::Db};
}

inline constexpr std::array<Param, static_cast<std::size_t>(ParamId::Count)> kParams{{
    {},
    {ParamId::Input, "INPUT", "deck", 0, 4, 0, 1, 1, false, Stepper::Decks, {}, Show::Deck},
    {ParamId::Length, "LENGTH", "beats", 0, 32, 4, 1, 1, false, Stepper::ListOrLoop, kLengthBeats, Show::Beats},
    {ParamId::Grid, "GRID", "beats", 1, 16, 4, 1, 1, false, Stepper::List, kGridBeats, Show::Beats},
    {ParamId::Offset, "OFFSET", "ms", -500, 500, 0, 5, 1, false, Stepper::Linear, {}, Show::Ms},
    {ParamId::Window, "WINDOW", "beats", 0, 0, 0, 1, 1, false, Stepper::Place, {}, Show::Place, false},
    {ParamId::Jump, "JUMP", "beats", 32, 32, 32, 1, 1, false, Stepper::Place, {}, Show::Beats},
    {ParamId::Level,
     "LEVEL",
     "0.1 dB",
     engine::kLevelOff,
     engine::kLevelMax10,
     0,
     10,
     1,
     false,
     Stepper::Linear,
     {},
     Show::Db},
    {ParamId::Pitch,
     "PITCH",
     "cents",
     -engine::kCentsMax,
     engine::kCentsMax,
     0,
     100,
     1,
     false,
     Stepper::Linear,
     {},
     Show::Semitones},
    {ParamId::Filter,
     "FILTER",
     "step",
     -engine::kFilterSteps,
     engine::kFilterSteps,
     0,
     1,
     1,
     false,
     Stepper::Linear,
     {},
     Show::Filter},
    {ParamId::Start, "START", "1/16 beat", 0, 0, 0, 1, 1, false, Stepper::Slices, {}, Show::StartBeat},
    {ParamId::Loop, "LENGTH", "1/4 beat", 0, 0, 0, 1, 1, false, Stepper::Halving, {}, Show::Quarters},
    {ParamId::Position,
     "POSITION",
     "frames",
     -engine::kPositionMax,
     engine::kPositionMax,
     0,
     1,
     1,
     true,
     Stepper::Linear,
     {},
     Show::FramesMs},
    {ParamId::Warp, "WARP", "", 0, 1, 0, 1, 1, false, Stepper::Linear, {}, Show::Warp},
    {ParamId::Marker, "MARKER", "1/4 beat", 1, 4, 2, 1, 1, false, Stepper::List, engine::kMarkerQuarters, Show::Marker},
    {ParamId::Step, "STEP", "1/4 beat", 0, 4, 0, 1, 1, false, Stepper::List, engine::kMarkerQuarters, Show::Step},
    {ParamId::SliceGap, "SLICE GAP", "", 0, 2, 1, 1, 1, false, Stepper::Linear, {}, Show::Gap},
    {ParamId::Disturb, "DISTURB", "slices", 0, engine::kDisturbMax, 0, 1, 1, false, Stepper::Linear, {}, Show::Count},
    {ParamId::Vary, "VARY", "bars", 0, 32, 0, 1, 1, false, Stepper::List, engine::kVaryBars, Show::Bars},
    stemLevelParam(ParamId::StemDrums, "DRUMS"),
    stemLevelParam(ParamId::StemBass, "BASS"),
    stemLevelParam(ParamId::StemVocals, "VOCALS"),
    stemLevelParam(ParamId::StemOther, "OTHER"),
}};

inline const Param& param(ParamId id) noexcept
{
    return kParams[static_cast<std::size_t>(id)];
}

// Each page's knobs, 1 to 6
inline constexpr std::array<ParamId, 6> kSamplingKnobs{ParamId::Input,  ParamId::Length, ParamId::Grid,
                                                       ParamId::Offset, ParamId::None,   ParamId::None};
// With a window on a track, which is cut on the track's own beats
inline constexpr std::array<ParamId, 6> kWindowKnobs{ParamId::Input, ParamId::Length, ParamId::Grid,
                                                     ParamId::None,  ParamId::Window, ParamId::Jump};
// With one on what MAIN or a take played, which is cut on the beats as LINE IN is
inline constexpr std::array<ParamId, 6> kPastKnobs{ParamId::Input,  ParamId::Length, ParamId::Grid,
                                                   ParamId::Offset, ParamId::Window, ParamId::Jump};
inline constexpr std::array<ParamId, 6> kTakeKnobs{ParamId::Level, ParamId::Pitch, ParamId::Filter,
                                                   ParamId::Start, ParamId::Loop,  ParamId::Position};
inline constexpr std::array<ParamId, 6> kSliceKnobs{ParamId::Warp,  ParamId::Marker, ParamId::SliceGap,
                                                    ParamId::Start, ParamId::Loop,   ParamId::Position};
inline constexpr std::array<ParamId, 6> kGrooveKnobs{ParamId::Vary,  ParamId::Step, ParamId::Disturb,
                                                     ParamId::Start, ParamId::Loop, ParamId::Position};
inline constexpr std::array<ParamId, 6> kStemKnobs{ParamId::StemDrums, ParamId::StemBass, ParamId::StemVocals,
                                                   ParamId::StemOther, ParamId::Level,    ParamId::Pitch};
inline ParamId knobParam(const std::array<ParamId, 6>& page, int knob) noexcept
{
    return knob >= 1 && knob <= 6 ? page[static_cast<std::size_t>(knob - 1)] : ParamId::None;
}

// What a turn needs to know beyond the value: the take's beats, PITCH's range in semitones, the deck's loop in beats.
struct ParamContext
{
    int beats = 4;
    int pitchRange = 12;
    int loopBeats = 0;
    int lengthBeats = 4; // LENGTH's own when the deck's loop does not set it
    double sampleRate = 44100;
    engine::TakeWarp warp;  // a new take's, from the settings
    int markerQuarters = 2; // the take's MARKER, which STEP starts at
};

// A fast turn's clicks, for a parameter that accelerates: `sinceMs` since its last click
inline int accelerated(const Param& p, int steps, double sinceMs) noexcept
{
    if (! p.accelerates)
        return steps;
    const int speed = sinceMs < 25 ? 32 : sinceMs < 50 ? 8 : sinceMs < 100 ? 2 : 1;
    return steps * (std::abs(steps) > 1 ? std::max(speed, 8) : speed);
}

// Along a list: from the first entry at or above `now`
inline int alongList(std::span<const int> list, int now, int steps) noexcept
{
    int at = 0;
    while (at + 1 < static_cast<int>(list.size()) && list[static_cast<std::size_t>(at)] < now)
        ++at;
    return list[static_cast<std::size_t>(std::clamp(at + steps, 0, static_cast<int>(list.size()) - 1))];
}

// A linear parameter's range: PITCH's is the PITCH RANGE setting's
inline int clampParam(ParamId id, int value, const ParamContext& c) noexcept
{
    const Param& p = param(id);
    int lo = p.min, hi = p.max;
    if (id == ParamId::Pitch)
        lo = -(hi = std::min(hi, c.pitchRange * 100));
    return std::clamp(value, lo, hi);
}

// A value turned by `steps` clicks, finer with `fine` where the parameter has a finer step. Decks are the page's.
inline int stepParam(ParamId id, int value, int steps, bool fine, const ParamContext& c) noexcept
{
    const Param& p = param(id);
    switch (p.stepper)
    {
    case Stepper::Linear:
        return clampParam(id, value + steps * (fine ? p.fine : p.step), c);
    case Stepper::List:
        return alongList(p.list, value, steps);
    case Stepper::ListOrLoop: // from the deck's loop when it set it. Turned down past the first, LOOP again
        if (value == 0)
            return alongList(p.list, c.loopBeats != 0 ? c.loopBeats : c.lengthBeats, steps);
        if (steps < 0 && value == p.list.front())
            return 0;
        return alongList(p.list, value, steps);
    case Stepper::Slices:
    case Stepper::Halving:
    case Stepper::Decks:
    case Stepper::Place:
        break;
    }
    return value;
}

// Where a tap on its label puts it: `start` for what the settings start (GRID, OFFSET, a warp), else its default. INPUT
// goes to MASTER and LENGTH to LOOP.
inline int resetParam(ParamId id, int start) noexcept
{
    switch (id)
    {
    case ParamId::Length:
        return 0;
    case ParamId::Grid:
    case ParamId::Offset:
    case ParamId::Warp:
    case ParamId::Marker:
    case ParamId::SliceGap:
        return start;
    default:
        return param(id).def;
    }
}

// A take's controls, read and written by parameter
inline int takeValue(const engine::TakeControls& k, ParamId id) noexcept
{
    switch (id)
    {
    case ParamId::Level:
        return k.level10;
    case ParamId::Pitch:
        return k.cents;
    case ParamId::Filter:
        return k.filter;
    case ParamId::Start:
        return k.start16;
    case ParamId::Loop:
        return k.lengthQuarters;
    case ParamId::Position:
        return k.position;
    case ParamId::Warp:
        return static_cast<int>(k.warp.mode);
    case ParamId::Marker:
        return k.warp.markerQuarters;
    case ParamId::Step:
        return k.stepQuarters;
    case ParamId::SliceGap:
        return static_cast<int>(k.warp.gap);
    case ParamId::Disturb:
        return k.groove.disturb;
    case ParamId::Vary:
        return k.groove.varyBars;
    case ParamId::StemDrums:
    case ParamId::StemBass:
    case ParamId::StemVocals:
    case ParamId::StemOther: // off is the stem's own switch, which keeps its level
    {
        const int s = stemOf(id);
        return (k.stems >> s & 1) != 0 ? k.stemLevels[static_cast<std::size_t>(s)] : engine::kLevelOff;
    }
    default:
        return 0;
    }
}

// What a take's parameter starts at, for a reset: a warp as the settings say
inline int takeStart(ParamId id, const ParamContext& c) noexcept
{
    return takeValue(engine::freshControls(c.warp), id);
}

// A value set outright: the nearest the parameter takes. Decks, slices and halvings are the page's.
inline int setParam(ParamId id, int value, const ParamContext& c) noexcept
{
    const Param& p = param(id);
    switch (p.stepper)
    {
    case Stepper::Linear:
        return clampParam(id, value, c);
    case Stepper::List:
        return alongList(p.list, value, 0);
    case Stepper::ListOrLoop:
        return value == 0 ? 0 : alongList(p.list, value, 0);
    case Stepper::Slices:
    case Stepper::Halving:
    case Stepper::Decks:
    case Stepper::Place:
        break;
    }
    return value;
}

// One change of one parameter, from a knob, a tap on its label, a setting or MIDI
inline constexpr int kNextTakes = -1; // the target of SAMPLING's parameters: the takes to come
struct ParamEdit
{
    enum class Kind : std::uint8_t
    {
        Step,  // turned by `value` clicks
        Set,   // set to `value`
        Reset, // put back
    };
    ParamId id = ParamId::None;
    int target = kNextTakes; // the takes to come, or a take's slot
    Kind kind = Kind::Step;
    int value = 0;
    bool fine = false; // SHIFT: the parameter's fine step
};

// A plain parameter's new value: stepped, set or put back to `start` (resetParam)
inline int editParam(const ParamEdit& e, int value, int start, const ParamContext& c) noexcept
{
    switch (e.kind)
    {
    case ParamEdit::Kind::Step:
        return stepParam(e.id, value, e.value, e.fine, c);
    case ParamEdit::Kind::Set:
        return setParam(e.id, e.value, c);
    case ParamEdit::Kind::Reset:
        return resetParam(e.id, start);
    }
    return value;
}

// A take's controls after an edit (kTakeKnobs, kSliceKnobs, kGrooveKnobs, kStemKnobs). `c.beats` is the take's. START
// picks a slice of the take as long as its LENGTH, and wraps around the take. LENGTH halves and doubles, from a quarter
// beat up to the beats the take recorded, never past them. Set outright, it takes the longest of those at or under the
// value. Either way START comes down to a slice of the new length. POSITION moves by frames, a turn's clicks already
// sped up.
inline engine::TakeControls editControl(engine::TakeControls k, const ParamEdit& e, const ParamContext& c) noexcept
{
    const int sixteenths = std::max(c.beats * 16, 1), quarters = std::max(c.beats * 4, 1);
    const bool reset = e.kind == ParamEdit::Kind::Reset;
    switch (e.id)
    {
    case ParamId::Level:
        k.level10 = editParam(e, k.level10, 0, c);
        break;
    case ParamId::Pitch:
        k.cents = editParam(e, k.cents, 0, c);
        break;
    case ParamId::Filter:
        k.filter = editParam(e, k.filter, 0, c);
        break;
    case ParamId::Position:
        k.position = editParam(e, k.position, 0, c);
        break;
    case ParamId::Warp:
        k.warp.mode = static_cast<engine::Warp>(editParam(e, takeValue(k, e.id), takeStart(e.id, c), c));
        break;
    case ParamId::Marker:
        k.warp.markerQuarters = editParam(e, takeValue(k, e.id), takeStart(e.id, c), c);
        break;
    case ParamId::Step: // on from MARKER's size, which it follows until it moves off it
    {
        const int to = reset || (e.kind == ParamEdit::Kind::Set && e.value == 0) ? 0 : editParam(e, k.stepSize(), 0, c);
        k.stepQuarters = k.stepQuarters == 0 && to == k.warp.markerQuarters ? 0 : to;
        break;
    }
    case ParamId::SliceGap:
        k.warp.gap = static_cast<engine::SliceGap>(editParam(e, takeValue(k, e.id), takeStart(e.id, c), c));
        break;
    case ParamId::Disturb:
        k.groove.disturb = static_cast<std::uint8_t>(editParam(e, takeValue(k, e.id), takeStart(e.id, c), c));
        break;
    case ParamId::Vary:
    {
        const int was = k.groove.varyBars;
        const bool turnsOn = was == 0 && e.kind == ParamEdit::Kind::Step && e.value > 0; // at kVaryFirst, not the least
        k.groove.varyBars = static_cast<std::uint8_t>(
            turnsOn ? stepParam(e.id, engine::kVaryFirst, e.value - 1, e.fine, c) : editParam(e, was, 0, c));
        break;
    }
    case ParamId::StemDrums:
    case ParamId::StemBass:
    case ParamId::StemVocals:
    case ParamId::StemOther: // a tap switches it off and back to its level. All the way down is off too
    {
        const int s = stemOf(e.id), was = takeValue(k, e.id);
        const auto bit = engine::stemBit(static_cast<engine::Stem>(s));
        const int to = reset ? was : editParam(e, was, 0, c);
        if (reset)
            k.stems ^= bit;
        else if (to != was)
        {
            const bool on = to > engine::kLevelOff;
            k.stems = static_cast<engine::StemMask>(on ? k.stems | bit : k.stems & ~bit);
            k.stemLevels[static_cast<std::size_t>(s)] = static_cast<std::int16_t>(on ? to : 0);
        }
        break;
    }
    case ParamId::Start:
    {
        const int slice = (k.lengthQuarters <= 0 ? quarters : k.lengthQuarters) * 4;
        const int slices = std::max(sixteenths / slice, 1);
        const int at = e.kind == ParamEdit::Kind::Set ? e.value / slice : k.start16 / slice + e.value;
        k.start16 = reset ? 0 : (at % slices + slices) % slices * slice;
        break;
    }
    case ParamId::Loop:
    {
        int q = k.lengthQuarters <= 0 ? quarters : k.lengthQuarters;
        if (e.kind == ParamEdit::Kind::Set)
            for (q = quarters; e.value > 0 && q > e.value && q % 2 == 0;)
                q /= 2;
        else
            for (int i = 0; ! reset && i < std::abs(e.value); ++i)
                if (e.value > 0 && q * 2 <= quarters)
                    q *= 2;
                else if (e.value < 0 && q % 2 == 0)
                    q /= 2;
        k.lengthQuarters = reset || q >= quarters ? 0 : q;
        const int slice = (k.lengthQuarters <= 0 ? quarters : k.lengthQuarters) * 4;
        k.start16 = k.start16 / slice * slice;
        if (k.start16 + slice > sixteenths) // a slice that would run past the take's end
            k.start16 = 0;
        break;
    }
    default:
        break;
    }
    return k;
}

// The value as the encoder strip shows it
inline std::string showParam(ParamId id, int value, const ParamContext& c)
{
    const Param& p = param(id);
    char text[24];
    switch (p.show)
    {
    case Show::Deck: // MASTER: the header marks which deck
        return gui::home::inputText(value);
    case Show::Beats:
        if (value != 0)
            return gui::home::beatsText(static_cast<float>(value));
        if (c.loopBeats != 0)
            return "LOOP " + gui::home::beatsText(static_cast<float>(c.loopBeats));
        return gui::home::beatsText(static_cast<float>(c.lengthBeats));
    case Show::Ms:
        std::snprintf(text, sizeof text, "%+d MS", value);
        return text;
    case Show::Db:
        if (value <= p.min)
            return "OFF";
        if (value == 0)
            return "0 DB";
        if (value % 10 == 0)
            std::snprintf(text, sizeof text, "%+d DB", value / 10);
        else
            std::snprintf(text, sizeof text, "%+.1f DB", value / 10.0);
        return text;
    case Show::Semitones:
        if (value == 0)
            return "0 ST";
        if (value % 100 == 0)
            std::snprintf(text, sizeof text, "%+d ST", value / 100);
        else
            std::snprintf(text, sizeof text, "%+.2f ST", value / 100.0);
        return text;
    case Show::Filter:
        if (value == 0)
            return "FLAT";
        std::snprintf(text, sizeof text, "%s %d", value < 0 ? "LP" : "HP", std::abs(value));
        return text;
    case Show::StartBeat:
        return gui::home::beatsText(1 + static_cast<float>(value) / 16); // the loop's first beat
    case Show::Quarters:
        return gui::home::beatsText(value == 0 ? static_cast<float>(c.beats) : static_cast<float>(value) / 4);
    case Show::FramesMs:
        if (value == 0)
            return "0 MS";
        std::snprintf(text, sizeof text, "%+.1f MS", value * 1000.0 / c.sampleRate);
        return text;
    case Show::Warp:
        return kWarpNames[static_cast<std::size_t>(std::clamp(value, p.min, p.max))];
    case Show::Step:
        return showParam(ParamId::Marker, value == 0 ? c.markerQuarters : value, c);
    case Show::Marker:
        return gui::home::beatsText(static_cast<float>(value) / 4) + " BEAT";
    case Show::Count:
        return std::to_string(value);
    case Show::Bars:
        return value == 0 ? "OFF" : std::to_string(value) + " BARS";
    case Show::Place:
    {
        const int beat = (value % 4 + 4) % 4, bar = (value - beat) / 4 + 1;
        return "BAR " + std::to_string(bar) + (beat == 0 ? "" : "." + std::to_string(beat + 1));
    }
    case Show::Gap:
        return kGapNames[static_cast<std::size_t>(std::clamp(value, p.min, p.max))];
    }
    return {};
}

// WINDOW over what just played: how far back it is, in bars and beats
inline std::string showBack(int beats)
{
    if (beats <= 0)
        return "NOW";
    const int bars = beats / 4, rest = beats % 4;
    return "-" + std::to_string(bars) + (rest == 0 ? "" : "." + std::to_string(rest)) +
           (bars == 1 && rest == 0 ? " BAR" : " BARS");
}

// The encoder strip's entry for a knob's parameter at `value`. Dim where a reset puts it, from `start` for GRID and
// OFFSET (resetParam)
inline gui::home::EncoderView encoderView(ParamId id, int value, const ParamContext& c, int start = 0)
{
    const Param& p = param(id);
    return {std::string(p.name), showParam(id, value, c), p.dims && value == resetParam(id, start)};
}
} // namespace app
