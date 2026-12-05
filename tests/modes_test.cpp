// Rephrase's two modes (app/Modes.h): what an empty pad and LIVE SAMPLING do in each.
#include "app/Modes.h"
#include "app/TakeNotice.h"
#include "gui/screens/home/HomeView.h"

#include <cstdio>

namespace
{
int failures = 0;
#define CHECK(x)                                                    \
    do                                                              \
    {                                                               \
        if (! (x))                                                  \
        {                                                           \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); \
            ++failures;                                             \
        }                                                           \
    } while (0)

void pads()
{
    using app::EmptyPad;
    CHECK(app::emptyPad(true, false) == EmptyPad::Arm);
    CHECK(app::emptyPad(false, false) == EmptyPad::Nothing);
    CHECK(app::emptyPad(true, true) == EmptyPad::Retro);
    CHECK(app::emptyPad(false, true) == EmptyPad::Retro);
}

void samplingButton()
{
    app::ModeState s; // the first run: performing, no monitor
    CHECK(! s.sampling && ! s.monitor);
    s = app::samplingPress(s, false); // into SAMPLING: the monitor comes on
    CHECK(s.sampling && s.monitor);
    s = app::samplingPress(s, true); // SHIFT: the monitor alone
    CHECK(s.sampling && ! s.monitor);
    s = app::samplingPress(s, false); // out: the monitor goes off
    CHECK(! s.sampling && ! s.monitor);
    s = app::samplingPress(s, true); // performing with the monitor
    CHECK(! s.sampling && s.monitor);
    s = app::samplingPress(s, false);
    CHECK(s.sampling && s.monitor);
}
void layouts()
{
    const app::ModeLayouts first;
    CHECK(first.of(true) == 0 && first.of(false) == 2); // SAMPLING on A, performing on C
    CHECK(app::layoutIndex("B") == 1 && app::layoutIndex("c") == 2 && app::layoutIndex("") == -1 &&
          app::layoutIndex("D") == -1);
    auto l = app::keptLayouts(-1, -1, 1, false); // an older file, performing: its layout is performing's
    CHECK(l.sampling == 0 && l.performing == 1);
    l = app::keptLayouts(-1, -1, 1, true);
    CHECK(l.sampling == 1 && l.performing == 2);
    l = app::keptLayouts(2, 0, 1, true); // the new keys win
    CHECK(l.sampling == 2 && l.performing == 0);
    l.set(false, 1);
    CHECK(l.of(false) == 1 && l.of(true) == 2);
}
} // namespace

namespace
{
// The reason a pad shows when a take cannot be made
// One look for each state of a pad, a new take of it shown as it records
void padLooks()
{
    using L = gui::home::PadLook;
    using S = gui::home::TakeCell::State;
    gui::home::TakeCell c;
    CHECK(gui::home::padLook(c) == L::Empty);
    c.state = S::Recording;
    CHECK(gui::home::padLook(c) == L::Recording);
    c.state = S::Playing;
    CHECK(gui::home::padLook(c) == L::Stopped);
    c.startWait = true;
    CHECK(gui::home::padLook(c) == L::Starting);
    c.startWait = false;
    c.onMain = true;
    CHECK(gui::home::padLook(c) == L::Playing);
    c.stopWait = true;
    CHECK(gui::home::padLook(c) == L::Stopping);
    c.next = S::Armed;
    CHECK(gui::home::padLook(c) == L::Armed);
}

void notices()
{
    using K = engine::TakeEvent::Kind;
    const auto of = [](K k, double v) { return app::takeNotice({k, 0, v}); };
    CHECK(of(K::Refused, 0) == "NO BEATS");
    CHECK(of(K::Refused, 1) == "TOO SHORT");
    CHECK(of(K::Refused, 2) == "TOO SOON");
    CHECK(of(K::Lost, 0) == "LOST");
    CHECK(of(K::Started, 1).empty());
}
} // namespace

int main()
{
    notices();
    padLooks();
    pads();
    samplingButton();
    layouts();
    if (failures == 0)
        std::printf("modes: all passed\n");
    return failures == 0 ? 0 : 1;
}
