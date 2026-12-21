// The effects under the knobs: what the FX page's six knobs do to one effect, how its values read, and its line in a
// session or layout.conf. Knob 1 picks the effect, 2 to 5 are its own and 6 is its amount. All of it comes from the
// engine's table (engine/Effects.h). MainFx keeps the effects of MAIN. Plain code, tested on the host
// (tests/fx_knobs_test.cpp).
#pragma once

#include "app/Params.h"
#include "engine/Effects.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstddef>
#include <cstdlib>
#include <string>
#include <string_view>

namespace app
{
inline constexpr int kFxPickKnob = 1, kFxAmountKnob = kFxPickKnob + engine::kFxKnobs;

// The next effect for MAIN or a take, `steps` along the table. It stops at either end, or goes round.
inline engine::FxType stepFx(engine::FxType from, int steps, bool main, bool round) noexcept
{
    using engine::FxType;
    const int by = steps > 0 ? 1 : -1;
    for (int left = std::abs(steps); left > 0; --left)
        for (int next = static_cast<int>(from) + by;; next += by)
        {
            if (next < 0 || next >= static_cast<int>(FxType::Count))
            {
                if (! round)
                    return from;
                next = by > 0 ? 0 : static_cast<int>(FxType::Count) - 1;
            }
            const auto type = static_cast<FxType>(next);
            const auto& d = engine::fxDef(type);
            if (main ? d.onMain : d.onTake)
            {
                from = type;
                break;
            }
        }
    return from;
}

// A click's worth of a knob, and with SHIFT one unit
inline int fxStep(const engine::FxParam& p, bool fine) noexcept
{
    const int range = p.max - p.min;
    if (fine || p.list != nullptr || range < 60)
        return 1;
    return range >= 2000 ? 100 : range >= 300 ? 10 : 5;
}

// An effect's own knob or its amount (2 to 6) turned by clicks or put back
inline engine::FxSlot editFxValue(engine::FxSlot s, int knob, ParamEdit::Kind kind, int value, bool fine) noexcept
{
    if (knob <= kFxPickKnob || knob > kFxAmountKnob)
        return s;
    const auto k = static_cast<std::size_t>(knob - kFxPickKnob - 1);
    const auto& p = engine::fxDef(s.type).params[k];
    int v = s.value[k];
    if (kind == ParamEdit::Kind::Step)
    {
        const int step = fxStep(p, fine);
        // From between two steps, the first click goes to the next one: 5, 10, 15 and not 1, 6, 11
        const int off = ((v % step) + step) % step;
        if (off != 0 && value != 0)
        {
            v += value > 0 ? step - off : -off;
            value += value > 0 ? -1 : 1;
        }
        v += value * step;
    }
    else
        v = kind == ParamEdit::Kind::Reset ? p.def : value;
    s.value[k] = static_cast<std::int16_t>(std::clamp(v, p.min, p.max));
    return s;
}

inline std::string fxText(const engine::FxParam& p, int value)
{
    std::string text;
    if (p.list != nullptr)
        text = p.list[std::clamp(value, p.min, p.max)];
    else
        text = (p.min < 0 && value > 0 ? "+" : "") + std::to_string(value);
    const std::string_view unit = p.unit;
    if (! unit.empty())
        text += (unit == "%" ? "" : " ") + std::string(unit);
    return text;
}

inline gui::home::EncoderView fxEncoder(const engine::FxSlot& s, int knob)
{
    const auto& d = engine::fxDef(s.type);
    if (knob == kFxPickKnob)
        return {"EFFECT", d.name, s.type == engine::FxType::None};
    const auto k = static_cast<std::size_t>(knob - kFxPickKnob - 1);
    const auto& p = d.params[k];
    if (*p.name == '\0')
        return {};
    return {p.name, fxText(p, s.value[k]), s.value[k] == p.def};
}

// An effect on the FX page: its name, its own knobs in a line, and its amount
inline gui::home::FxTile fxTile(const engine::FxSlot& s)
{
    gui::home::FxTile t;
    const auto& d = engine::fxDef(s.type);
    t.name = d.name;
    t.empty = s.type == engine::FxType::None;
    if (t.empty)
        return t;
    for (std::size_t k = 0; k < static_cast<std::size_t>(engine::kFxAmount); ++k)
        if (*d.params[k].name != '\0')
            t.knobs += (t.knobs.empty() ? "" : " \xC2\xB7 ") + fxText(d.params[k], s.value[k]);
    t.amount = static_cast<float>(s.value[engine::kFxAmount]) / 100.0f;
    return t;
}

// An effect as a line keeps it: its key, then its values. "echo 3 50 0 0 35"
inline std::string fxLine(const engine::FxSlot& s)
{
    std::string line = engine::fxDef(s.type).key;
    for (const int v : s.value)
        line += " " + std::to_string(v);
    return line;
}

// The effect of such a line, its values kept to their ranges. An effect not known, or not for MAIN or a take, is none.
inline engine::FxSlot fxOfLine(std::string_view line, bool main) noexcept
{
    const auto word = [&line]
    {
        const auto end = std::min(line.find(' '), line.size());
        const auto w = line.substr(0, end);
        line.remove_prefix(std::min(end + 1, line.size()));
        return w;
    };
    const auto key = word();
    for (int t = 1; t < static_cast<int>(engine::FxType::Count); ++t)
    {
        const auto type = static_cast<engine::FxType>(t);
        const auto& d = engine::fxDef(type);
        if (key != d.key || ! (main ? d.onMain : d.onTake))
            continue;
        auto s = engine::freshFx(type);
        for (auto& v : s.value)
        {
            const auto w = word();
            std::int16_t read = 0;
            if (std::from_chars(w.data(), w.data() + w.size(), read).ec == std::errc{})
                v = read;
        }
        return engine::fittedFx(s);
    }
    return {};
}

// MAIN's effects: each keeps its own knobs, and all share the amount, as FX LEVEL is one fader
class MainFx
{
public:
    static constexpr int kStartAmount = 50; // until FX LEVEL moves
    static constexpr std::string_view kKey = "main_fx";

    MainFx() noexcept
    {
        for (std::size_t t = 0; t < each_.size(); ++t)
            each_[t] = engine::freshFx(static_cast<engine::FxType>(t));
        setAmount(kStartAmount);
    }
    const engine::FxSlot& chosen() const noexcept { return each_[static_cast<std::size_t>(type_)]; }
    void choose(int steps, bool round) noexcept { type_ = stepFx(type_, steps, true, round); }
    void setAmount(int percent) noexcept
    {
        for (auto& s : each_)
            s.value[engine::kFxAmount] = static_cast<std::int16_t>(std::clamp(percent, 0, 100));
    }
    void edit(int knob, ParamEdit::Kind kind, int value, bool fine) noexcept
    {
        if (knob == kFxPickKnob)
        {
            if (kind == ParamEdit::Kind::Step)
                choose(value, false);
            return;
        }
        if (knob == kFxAmountKnob && kind == ParamEdit::Kind::Reset)
            return setAmount(kStartAmount);
        auto& s = each_[static_cast<std::size_t>(type_)];
        s = editFxValue(s, knob, kind, value, fine);
        if (knob == kFxAmountKnob)
            setAmount(s.value[engine::kFxAmount]);
    }
    // Its lines in layout.conf: the effect chosen, then each one's knobs
    std::string kept() const
    {
        std::string out = std::string(kKey) + "=" + engine::fxDef(type_).key + "\n";
        for (const auto& s : each_)
            if (const auto& d = engine::fxDef(s.type); d.onMain)
                out += std::string(kKey) + "_" + d.key + "=" + fxLine(s) + "\n";
        return out;
    }
    // Takes them back. `get(key)` is the line's value, empty when there is none. The amount is the last one kept.
    template <typename Get> void read(Get&& get)
    {
        for (auto& s : each_)
        {
            const auto& d = engine::fxDef(s.type);
            if (! d.onMain)
                continue;
            if (const auto f = fxOfLine(get(std::string(kKey) + "_" + d.key), true); f.type == s.type)
                s = f;
        }
        if (const auto f = fxOfLine(get(std::string(kKey)), true); f.type != engine::FxType::None)
            type_ = f.type;
        setAmount(chosen().value[engine::kFxAmount]);
    }
    bool operator==(const MainFx&) const = default;

private:
    std::array<engine::FxSlot, static_cast<std::size_t>(engine::FxType::Count)> each_{};
    engine::FxType type_ = engine::FxType::Echo;
};
} // namespace app
