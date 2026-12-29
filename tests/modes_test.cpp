// Rephrase's two modes (app/Modes.h): what an empty pad and the SAMPLING key do in each.
#include "app/Browse.h"
#include "app/Modes.h"
#include "app/TakeNotice.h"
#include "gui/screens/home/HomeView.h"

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
void startScreen()
{
    app::StartScreen s;
    CHECK(s.shown()); // from the first frame
    s.follow(true);
    CHECK(s.shown());
    s.follow(false); // a take
    CHECK(! s.shown());
    s.follow(true); // the pads emptied by hand
    CHECK(! s.shown());
    s.ask(); // a new session, whose pads are not empty yet
    s.follow(false);
    CHECK(! s.shown());
    s.follow(true);
    CHECK(s.shown());
    s.leave(); // a view picked
    s.follow(true);
    CHECK(! s.shown());
}

void layouts()
{
    using gui::home::Layout;
    CHECK(app::layoutNamed("A") == Layout::Sequence && app::layoutNamed("C") == Layout::Grid);
    CHECK(app::layoutNamed("") == Layout::Pads && app::layoutNamed("E") == Layout::Pads); // the first run
    CHECK(app::layoutNamed("D") == Layout::Loop);
    // The kept file: the PHONES blend is not in it
    CHECK(app::keptText(Layout::Grid, {false, true}, 0) == "view=C\ninput_monitor=1\nlast_session=0\n");
    CHECK(app::keptText(Layout::Pads, {true, true}, 12) ==
          "view=B\ninput_monitor=0\nlast_session=12\n"); // SAMPLING's own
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

// View C's span under the browse knob
void zoom()
{
    CHECK(app::zoomedBars(4, 0) == 4 && app::zoomedBars(4, 1) == 8 && app::zoomedBars(4, -2) == 1);
    CHECK(app::zoomedBars(16, 2) == 16 && app::zoomedBars(1, -1) == 1);
}

void notices()
{
    using K = engine::TakeEvent::Kind;
    const auto of = [](K k, double v) { return app::takeNotice({k, 0, v}); };
    CHECK(of(K::Refused, 0) == "NO BEATS");
    CHECK(of(K::Refused, 1) == "TOO SHORT");
    CHECK(of(K::Refused, 2) == "TOO SOON");
    CHECK(of(K::Refused, engine::kRefusedOnMain) == "ON MAIN");
    CHECK(of(K::Lost, 0) == "LOST");
    CHECK(of(K::Started, 1).empty());
}
} // namespace

int main()
{
    notices();
    zoom();
    padLooks();
    samplingButton();
    startScreen();
    layouts();
    if (failures == 0)
        std::printf("modes: all passed\n");
    return failures == 0 ? 0 : 1;
}
