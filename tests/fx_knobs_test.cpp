// Host test for the effects under the knobs: steps, what they show, and the lines a session and layout.conf keep.
#include "app/FxKnobs.h"

#include <cstdio>
#include <map>

namespace
{
using engine::FxType;
using Kind = app::ParamEdit::Kind;
int failures = 0;

#define CHECK(cond)                                                                                                    \
    do                                                                                                                 \
    {                                                                                                                  \
        if (! (cond))                                                                                                  \
        {                                                                                                              \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                                                \
            ++failures;                                                                                                \
        }                                                                                                              \
    } while (false)

void picking()
{
    // A take's list stops at its ends and passes over what is for MAIN only
    CHECK(app::stepFx(FxType::None, -1, false, false) == FxType::None);
    CHECK(app::stepFx(FxType::Reverb, 1, false, false) == FxType::Ducker);
    CHECK(app::stepFx(FxType::None, 100, false, false) == FxType::Washout);
    // MAIN's goes round with the FX button, and is never NONE
    CHECK(app::stepFx(FxType::Reverb, 1, true, true) == FxType::Repeat);
    CHECK(app::stepFx(FxType::Ducker, 1, true, true) == FxType::Washout);
    CHECK(app::stepFx(FxType::Washout, 1, true, true) == FxType::Echo);
    CHECK(app::stepFx(FxType::Echo, -1, true, true) == FxType::Washout);
    CHECK(app::stepFx(FxType::Washout, 1, true, false) == FxType::Washout);
    CHECK(app::stepFx(FxType::Echo, -1, true, false) == FxType::Echo);
}

void turning()
{
    const auto drive = engine::freshFx(FxType::Compressor);
    const auto attack = [&](engine::FxSlot s, int clicks, bool fine)
    { return app::editFxValue(s, 4, Kind::Step, clicks, fine); };
    CHECK(attack(drive, 1, false).value[2] == 15 && attack(drive, 1, true).value[2] == 11);
    const auto least = attack(drive, -50, false);
    CHECK(least.value[2] == 1 && attack(least, 1, false).value[2] == 5); // on the round numbers again
    CHECK(app::editFxValue(least, 4, Kind::Reset, 0, false).value[2] == 10);
    CHECK(app::editFxValue(drive, 6, Kind::Set, 500, false).value[engine::kFxAmount] == 100);
    CHECK(app::editFxValue(drive, 1, Kind::Step, 1, false) == drive);
    const auto lofi = engine::freshFx(FxType::LoFi);
    CHECK(app::editFxValue(lofi, 5, Kind::Step, 3, false) == lofi); // no knob there
    CHECK(app::fxEncoder(lofi, 5).name.empty());
}

void shown()
{
    const auto echo = engine::freshFx(FxType::Echo);
    CHECK(app::fxEncoder(echo, 1).value == "ECHO" && app::fxEncoder(echo, 1).name == "EFFECT");
    CHECK(app::fxEncoder(echo, 6).name == "AMOUNT" && app::fxEncoder(echo, 6).value == "35%");
    CHECK(app::fxEncoder(echo, 2).dim && app::fxEncoder(echo, 2).value == "3/4 BEAT");
    CHECK(app::fxEncoder(engine::FxSlot{}, 1).value == "NONE" && app::fxEncoder(engine::FxSlot{}, 6).name.empty());
    CHECK(app::fxTile(engine::FxSlot{}).empty && ! app::fxTile(echo).empty);
}

void lines()
{
    for (int t = 1; t < static_cast<int>(FxType::Count); ++t)
    {
        auto s = engine::freshFx(static_cast<FxType>(t));
        const bool main = ! engine::fxDef(s.type).onTake;
        s = app::editFxValue(s, 2, Kind::Step, 1, false);
        CHECK(app::fxOfLine(app::fxLine(s), main) == s);
    }
    CHECK(app::fxOfLine("granular 1 2 3 4 5", false) == engine::FxSlot{}); // a later version's
    CHECK(app::fxOfLine("repeat 1 0 0 0 50", false) == engine::FxSlot{});  // MAIN's only
    CHECK(app::fxOfLine("echo 99 999 x", false).value[0] == 6 && app::fxOfLine("echo 99 999 x", false).value[1] == 100);
    CHECK(app::fxOfLine("echo", false) == engine::freshFx(FxType::Echo));
}

void onMain()
{
    app::MainFx m;
    CHECK(m.chosen().type == FxType::Echo && m.chosen().value[engine::kFxAmount] == app::MainFx::kStartAmount);
    m.setAmount(80); // FX LEVEL is every effect's
    m.edit(2, Kind::Step, -1, false);
    m.edit(app::kFxAmountKnob, Kind::Step, 5, false); // and only FX LEVEL's
    m.edit(app::kFxAmountKnob, Kind::Reset, 0, false);
    const auto echo = m.chosen();
    m.choose(1, true);
    CHECK(m.chosen().type == FxType::Reverb && m.chosen().value[engine::kFxAmount] == 80);
    m.choose(-1, true);
    CHECK(m.chosen() == echo); // as it was left
    m.choose(-1, true);        // the ducker

    std::map<std::string, std::string> file;
    const auto text = m.kept();
    for (std::size_t at = 0; at < text.size();)
    {
        const auto end = text.find('\n', at), eq = text.find('=', at);
        file[text.substr(at, eq - at)] = text.substr(eq + 1, end - eq - 1);
        at = end + 1;
    }
    app::MainFx back;
    back.read([&file](const std::string& key) { return file[key]; });
    CHECK(back.chosen() == m.chosen());
    back.choose(1, true);
    CHECK(back.chosen() == echo);
    app::MainFx none; // no file yet
    none.read([](const std::string&) { return std::string{}; });
    CHECK(none == app::MainFx{});
}
} // namespace

int main()
{
    picking();
    turning();
    shown();
    lines();
    onMain();
    if (failures == 0)
        std::printf("fx_knobs: all passed\n");
    return failures == 0 ? 0 : 1;
}
