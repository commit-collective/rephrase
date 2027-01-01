// The settings page: its groups, the browse knob over them, and what a touch sets.
#include "app/ControlsList.h"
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
    CHECK(p.view.groups.size() == 7 && p.view.groups[0].name == "PLAYING" && p.view.groups[5].readings);
    int next = 0;
    for (const auto& g : p.view.groups)
    {
        CHECK(g.first == next && g.count > 0 && (g.controls || g.count <= gui::settings::kGroupRows));
        next += g.controls ? 0 : g.count;
    }
    CHECK(next == static_cast<int>(p.view.rows.size()) && p.view.groups.back().controls);
    // The knob goes on into the next group, and stops at the ends
    p.turn(p.view.groups[0].count);
    CHECK(gui::settings::groupInFocus(p.view) == 1);
    p.turn(100);
    CHECK(gui::settings::groupInFocus(p.view) == 6);
    p.tap(gui::settings::groupBox(1));
    CHECK(p.view.focus == p.view.groups[1].first && p.row().label == "TAKE NAME");
}

// The page takes the browse knob and BACK while it edits. The rest still plays, its releases too.
void passes()
{
    using K = ControlEvent::Kind;
    Page p;
    for (const auto c : {Control::Knob1, Control::Pad1, Control::Play, Control::Rec, Control::Bar1})
        for (const auto k : {K::Press, K::Turn, K::Release})
            CHECK(! p.page.control({k, c, 1}, 0));
    CHECK(p.page.control({K::Turn, Control::Selector, 1}, 0));
    CHECK(p.page.control({K::Release, Control::SelectorPush, 0}, 0));
    CHECK(! p.page.control({K::Press, Control::Back, 1}, 0));
    p.push();
    CHECK(p.view.editing && p.page.control({K::Press, Control::Back, 1}, 0) && ! p.view.editing);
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

void controls()
{
    using gui::settings::kShortcutsBox;
    Page p;
    p.tap(gui::settings::groupBox(6));
    const int first = p.view.groups[6].first, pages = static_cast<int>(app::kPageLinks.size());
    const int last = first + p.view.groups[6].count - 1;
    CHECK(p.view.focus == first && ! p.page.takePage());
    // The knob goes to a page and a push opens it, and a touch opens one at once
    p.turn(2);
    p.push();
    CHECK(p.page.takePage() == app::Page({app::PageKind::Layout, 2, false}) && ! p.page.takePage());
    p.tap(gui::settings::pageBox(5));
    CHECK(p.page.takePage() == app::Page({app::PageKind::Slice}) && ! p.view.editing);
    p.tap(gui::settings::pageBox(pages - 1)); // the settings: their first group
    CHECK(! p.page.takePage() && p.view.focus == 0);
    // The shortcuts scroll with the knob or a finger, and stop at both ends
    p.tap(gui::settings::groupBox(6));
    p.tap(gui::settings::tabBox(true));
    CHECK(p.view.focus == first + pages);
    p.push();
    CHECK(! p.page.takePage() && ! p.view.editing);
    p.tap(kShortcutsBox);
    const int y = static_cast<int>(kShortcutsBox.y + kShortcutsBox.h * 0.5f);
    p.page.drag(y - 65);
    CHECK(p.view.focus == first + pages + 2);
    p.page.drag(y + 200);
    CHECK(p.view.focus == first + pages);
    p.page.drag(y - 2000);
    CHECK(p.view.focus == last);
    p.turn(5);
    CHECK(p.view.focus == last);
    // At the end the last one shows, and one row less would hide it
    const auto end = [](int top)
    { return gui::settings::eachShortcut(app::kShortcuts, top, [](const gui::settings::Shortcut&, bool, float) {}); };
    const int count = static_cast<int>(app::kShortcuts.size()), top = last - first - pages;
    CHECK(top > 0 && end(top) == count && end(top - 1) < count);
    p.tap(gui::settings::tabBox(false));
    p.page.drag(0); // the finger is not on the list
    CHECK(p.view.focus == first);
}
} // namespace

int main()
{
    groups();
    passes();
    controls();
    touches();
    if (failures == 0)
        std::printf("settings page: all passed\n");
    return failures == 0 ? 0 : 1;
}
