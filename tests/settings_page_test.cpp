// The settings page: its groups, the browse knob over them, and what a touch sets.
#include "app/SettingsPage.h"
#include "base/os/Fpu.h"

#include <cstdio>

// The unit's FPU switch (base/os/posix/Fpu.cpp is ARM's): nothing to switch for a file thread on the host
void base::os::setDenormalsFlushToZero(bool) noexcept {}

namespace
{
int failures = 0;
#define CHECK(cond)                                                                                                    \
    do                                                                                                                 \
    {                                                                                                                  \
        if (! (cond))                                                                                                  \
        {                                                                                                              \
            std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);                                                \
            ++failures;                                                                                                \
        }                                                                                                              \
    } while (0)

using hal::Control;
using hal::ControlEvent;

struct Page
{
    base::threads::ThreadMap map;
    app::FileWriter writer{map};
    app::SettingsPage page{{}, "", writer};
    const gui::settings::SettingsView& view = page.view();

    Page() { page.open(); }
    void turn(int steps)
    {
        page.control({ControlEvent::Kind::Turn, Control::Selector, static_cast<std::int16_t>(steps)}, 0);
    }
    void push() { page.control({ControlEvent::Kind::Press, Control::SelectorPush, 1}, 0); }
    void tap(const gui::home::Box& b)
    {
        page.touch(static_cast<int>(b.x + b.w * 0.5f), static_cast<int>(b.y + b.h * 0.5f), 0);
    }
    const gui::settings::SettingRow& row() const { return view.rows[static_cast<std::size_t>(view.focus)]; }
};

void groups()
{
    Page p;
    CHECK(p.view.groups.size() == 6 && p.view.groups[0].name == "PLAYING" && p.view.groups[5].readings);
    int next = 0;
    for (const auto& g : p.view.groups)
    {
        CHECK(g.first == next && g.count > 0 && g.count <= gui::settings::kGroupRows);
        next += g.count;
    }
    CHECK(next == static_cast<int>(p.view.rows.size()));
    // The knob goes on into the next group, and stops at the ends
    p.turn(p.view.groups[0].count);
    CHECK(gui::settings::groupInFocus(p.view) == 1);
    p.turn(100);
    CHECK(gui::settings::groupInFocus(p.view) == 5);
    p.tap(gui::settings::groupBox(1));
    CHECK(p.view.focus == p.view.groups[1].first && p.row().label == "CAPTURE");
}

void touches()
{
    Page p;
    CHECK(p.row().label == "LAUNCH QUANTIZE" && p.row().chosen == 1);
    p.tap(gui::settings::choiceBox(0, 2, 4)); // at once
    CHECK(p.row().chosen == 2 && p.page.value("launch_quantize") == "8");
    CHECK(p.page.takeChanged() == std::vector<std::string>{"launch_quantize"});
    p.tap(gui::settings::choiceBox(0, 2, 4)); // already so
    CHECK(p.page.takeChanged().empty());
    // A value without choices has a button on each side
    p.tap(gui::settings::stepBox(3, true));
    CHECK(p.row().label == "PITCH RANGE" && p.row().choices.empty() && p.page.value("pitch_range") == "13");
    p.tap(gui::settings::stepBox(3, false));
    CHECK(p.page.value("pitch_range") == "12");
    // What the knob was setting is dropped by a touch elsewhere
    p.push();
    p.turn(5);
    CHECK(p.view.editing && p.row().value == "17 ST");
    p.tap(gui::settings::choiceBox(2, 1, 2));
    CHECK(! p.view.editing && p.page.value("pitch_range") == "12" && p.page.value("tempo_match") == "halfdouble");
    p.push();
    p.turn(-1);
    p.push();
    CHECK(p.page.value("tempo_match") == "normal");
}
} // namespace

int main()
{
    groups();
    touches();
    if (failures == 0)
        std::printf("settings page: all passed\n");
    return failures == 0 ? 0 : 1;
}
