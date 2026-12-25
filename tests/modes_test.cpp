// Rephrase's two modes (app/Modes.h): what an empty pad and LIVE SAMPLING do in each.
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
    CHECK(app::layoutIndex("D") == 3 && app::layoutIndex("e") == -1);
    CHECK(first.of(true) == 0 && first.of(false) == 2); // SAMPLING on A, performing on C
    CHECK(app::layoutIndex("B") == 1 && app::layoutIndex("c") == 2 && app::layoutIndex("") == -1);
    auto l = app::keptLayouts(-1, -1, 1, false); // an older file, performing: its layout is performing's
    CHECK(l.sampling == 0 && l.performing == 1);
    l = app::keptLayouts(-1, -1, 1, true);
    CHECK(l.sampling == 1 && l.performing == 2);
    l = app::keptLayouts(2, 0, 1, true); // the new keys win
    CHECK(l.sampling == 2 && l.performing == 0);
    l.set(false, 1);
    CHECK(l.of(false) == 1 && l.of(true) == 2);
    // The kept file: the PHONES blend is not in it
    CHECK(app::keptText(l, true, false) == "layout_sampling=C\nlayout_performing=B\ninput_monitor=1\nsampling=0\n");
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

// The browse knob's cursor: decks 1 to 4, then the pads with a take in order. It shows where it was after it hid,
// and a press makes a deck the input or selects a take.
void browse()
{
    using K = app::BrowseItem::Kind;
    app::BrowseCursor c;
    app::BrowseCursor::Takes takes{};
    takes[2] = takes[9] = true;
    CHECK(! c.shown(0));
    c.turn(1, takes, 0); // the first turn shows it on deck 1
    CHECK(c.shown(0) && c.item() == (app::BrowseItem{K::Deck, 1}));
    c.turn(4, takes, 100); // past the decks: pad 3
    CHECK(c.item() == (app::BrowseItem{K::Take, 2}));
    c.turn(5, takes, 200); // kept to the last: pad 10
    CHECK(c.item() == (app::BrowseItem{K::Take, 9}));
    c.turn(-2, takes, 300);
    CHECK(c.item() == (app::BrowseItem{K::Deck, 4}));
    CHECK(c.shown(300 + app::kBrowseIdleMs - 1) && ! c.shown(300 + app::kBrowseIdleMs));
    c.turn(1, takes, 10000); // hidden: shown again where it was
    CHECK(c.item() == (app::BrowseItem{K::Deck, 4}));
    c.turn(1, takes, 10100);
    takes[2] = false; // its take deleted: the next one
    c.turn(0, takes, 10200);
    CHECK(c.item() == (app::BrowseItem{K::Take, 9}));
    const auto deck = app::browseAction({K::Deck, 3}), take = app::browseAction({K::Take, 9});
    CHECK(deck.input == 3 && deck.select == -1 && take.input == -1 && take.select == 9);
    CHECK(app::browseAction({}).input == -1 && app::browseAction({}).select == -1);
    CHECK(app::zoomedBars(4, 0) == 4 && app::zoomedBars(4, 1) == 8 && app::zoomedBars(4, -2) == 1);
    CHECK(app::zoomedBars(16, 2) == 16 && app::zoomedBars(1, -1) == 1);
}

// The strip's lamps for the PHONES blend: none in the middle, a bar up for the cue and down for MAIN
void stripLamps()
{
    const auto count = [](const std::array<bool, 8>& l)
    {
        int n = 0;
        for (bool b : l)
            n += b ? 1 : 0;
        return n;
    };
    CHECK(count(app::phonesStripLamps(64)) == 0);
    const auto cue = app::phonesStripLamps(127), main = app::phonesStripLamps(0);
    CHECK(count(cue) == 4 && cue[4] && cue[7] && ! cue[3]);
    CHECK(count(main) == 4 && main[3] && main[0] && ! main[4]);
    const auto half = app::phonesStripLamps(96);
    CHECK(count(half) == 2 && half[4] && half[5]);
    const auto low = app::phonesStripLamps(50);
    CHECK(count(low) == 1 && low[3]);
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
    browse();
    stripLamps();
    padLooks();
    pads();
    samplingButton();
    layouts();
    if (failures == 0)
        std::printf("modes: all passed\n");
    return failures == 0 ? 0 : 1;
}
