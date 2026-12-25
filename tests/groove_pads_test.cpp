// HOT SLICE's pads (app/GroovePads.h): taps, fills, and two pads of a row at once.
#include "app/GroovePads.h"

#include <cstdio>

namespace
{
int failures = 0;
#define CHECK(x)                                                                                                       \
    do                                                                                                                 \
        if (! (x))                                                                                                     \
        {                                                                                                              \
            std::printf("FAILED %s:%d: %s\\n", __FILE__, __LINE__, #x);                                                \
            ++failures;                                                                                                \
        }                                                                                                              \
    while (false)

const app::GroovePads::Take kTake{3, 41};

void places()
{
    CHECK(app::grooveRow(12) == 0 && app::groovePick(12) == 1); // the top left pad: SHUFFLE, subtle
    CHECK(app::grooveRow(3) == 3 && app::groovePick(3) == 4);   // the bottom right one: MUTE, wild
}

void tapsStay()
{
    app::GroovePads pads;
    engine::Groove g = pads.press(12, kTake, 0, {});
    CHECK(g.pick[0] == 1 && pads.held());
    CHECK(! pads.release(12, 100) && ! pads.held());
    g = pads.press(14, kTake, 1000, g); // another of its row takes its place
    CHECK(g.pick[0] == 3 && ! pads.release(14, 1100));
    g = pads.press(8, kTake, 2000, g); // another row: both on
    CHECK(g.pick[0] == 3 && g.pick[1] == 1 && ! pads.release(8, 2100));
    g = pads.press(14, kTake, 3000, g); // the one on: off
    CHECK(g.pick[0] == 0 && g.pick[1] == 1 && ! pads.release(14, 3100));
}

void fillsGoBack()
{
    app::GroovePads pads;
    engine::Groove g = pads.press(5, kTake, 0, {{0, 0, 1, 0}, {}});
    CHECK(g.pick[2] == 2);
    CHECK(pads.release(5, 900) == kTake);
    CHECK(pads.back(5, g).pick[2] == 1);
    // Two of a row: the last one counts, and what was on before both comes back
    g = pads.press(4, kTake, 1000, {{0, 0, 4, 0}, {}});
    g = pads.press(6, kTake, 1500, g);
    CHECK(g.pick[2] == 3 && ! pads.release(4, 2500));
    CHECK(pads.release(6, 2600) == kTake && pads.back(6, g).pick[2] == 4);
    // On two takes at once, each ends on its own
    const app::GroovePads::Take other{4, 42};
    const engine::Groove a = pads.press(0, kTake, 3000, {{0, 0, 0, 2}, {}});
    const engine::Groove b = pads.press(1, other, 3100, {{0, 0, 0, 3}, {}});
    CHECK(pads.release(0, 4000) == kTake && pads.back(0, a).pick[3] == 2 && pads.held());
    CHECK(pads.release(1, 4100) == other && pads.back(1, b).pick[3] == 3 && ! pads.held());
    // Forgotten: what is on stays
    g = pads.press(0, kTake, 3000, {});
    pads.cancel();
    CHECK(! pads.held() && ! pads.release(0, 9000));
}
} // namespace

int main()
{
    places();
    tapsStay();
    fillsGoBack();
    std::printf(failures == 0 ? "groove pads: ok\n" : "groove pads: %d failed\n", failures);
    return failures == 0 ? 0 : 1;
}
