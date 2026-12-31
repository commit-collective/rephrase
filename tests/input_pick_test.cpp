// INPUT's rules (app/InputPick.h): knob 1 and MASTER's input.select.
#include "app/InputPick.h"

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

void knob()
{
    using app::knobInput;
    CHECK(knobInput(2, 3, 1) == 3);
    using gui::home::kInputLibrary, gui::home::kInputMain, gui::home::kInputTake;
    CHECK(knobInput(4, 3, 1) == kInputLibrary); // past deck 4: LIBRARY, MAIN, then the takes
    CHECK(knobInput(4, 3, 2) == kInputMain);
    CHECK(knobInput(4, 3, 3) == kInputTake);
    CHECK(knobInput(kInputLibrary, 3, -1) == 4);
    CHECK(knobInput(kInputTake + 2, 3, -6) == 3);
    CHECK(knobInput(kInputTake + 14, 3, 5) == kInputTake + 15); // stops at take 16
    CHECK(knobInput(kInputMain, 3, -30) == 0);
    CHECK(knobInput(1, 3, -1) == 0); // below deck 1: MASTER
    CHECK(knobInput(2, 3, -5) == 0);
    CHECK(knobInput(0, 3, 1) == 3);  // from MASTER: the deck it follows
    CHECK(knobInput(0, 0, 1) == 1);  // no master: deck 1
    CHECK(knobInput(0, 3, -1) == 0); // down from MASTER stays MASTER
    CHECK(knobInput(6, 2, -1) == 2); // a player past 4: the deck MASTER follows
    // Takes read from the players: MASTER, LIBRARY, MAIN and the takes alone
    CHECK(knobInput(0, 3, 1, true) == kInputLibrary);
    CHECK(knobInput(0, 3, -1, true) == 0);
    CHECK(knobInput(kInputLibrary, 3, -1, true) == 0);
    CHECK(knobInput(kInputTake, 3, -1, true) == kInputMain);
    CHECK(knobInput(kInputTake + 14, 3, 5, true) == kInputTake + 15);
    CHECK(knobInput(2, 2, -1, true) == 0); // a deck picked on the screen
    CHECK(knobInput(2, 2, 1, true) == kInputLibrary);
}

void autoSelect()
{
    app::AutoSelect a;
    a.enter();
    CHECK(a.follow(2) == 2); // entering MASTER fires with the master
    CHECK(a.follow(2) == 0); // the same master again: nothing
    CHECK(a.follow(3) == 3); // a new master
    CHECK(a.follow(0) == 0); // no master for a moment
    CHECK(a.follow(3) == 0); // and back: not a change
    CHECK(a.follow(5) == 0); // a player past 4 never fires
    CHECK(a.follow(2) == 2);
    a.enter(); // MASTER again, from a picked deck
    CHECK(a.follow(2) == 2);
}
} // namespace

int main()
{
    knob();
    autoSelect();
    if (failures == 0)
        std::printf("input pick: all passed\n");
    return failures == 0 ? 0 : 1;
}
