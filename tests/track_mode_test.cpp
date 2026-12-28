// TRACK's key and the pages that ask for the mode (app/TrackMode.h)
#include "app/TrackMode.h"

#include <cstdio>

namespace
{
int failures = 0;
#define CHECK(x)                                                                                                       \
    do                                                                                                                 \
        if (! (x))                                                                                                     \
        {                                                                                                              \
            std::printf("FAILED %s:%d: %s\n", __FILE__, __LINE__, #x);                                                 \
            ++failures;                                                                                                \
        }                                                                                                              \
    while (false)

void tapsAndHolds()
{
    app::TrackMode t;
    t.press(1000);
    CHECK(t.on());
    t.release(1100);
    CHECK(t.on()); // a tap stays
    t.press(2000);
    t.release(2100);
    CHECK(! t.on());
    t.press(3000); // held
    CHECK(t.on());
    t.release(3000 + app::TrackMode::kHoldMs);
    CHECK(! t.on());
    t.press(4000); // short, but a pad was picked with it
    t.pad();
    t.release(4100);
    CHECK(! t.on());
    t.pad(); // without the key it is no matter
    t.press(5000);
    t.release(5100);
    CHECK(t.on());
}

void pages()
{
    app::TrackMode t;
    t.page(true); // FX
    CHECK(t.on());
    t.page(false); // HOT SLICE
    CHECK(! t.on());
    t.press(0); // held there, for another take
    t.pad();
    CHECK(t.on());
    t.release(100);
    CHECK(! t.on());
    t.page(true);
    t.page({}); // back on the layout, as it was
    CHECK(! t.on());

    t.press(1000);
    t.release(1100);
    t.page(false);
    CHECK(! t.on());
    t.page({});
    CHECK(t.on());
    t.page({});
    CHECK(t.on());

    t.page(true);
    t.press(2000); // turned off on the page, by hand
    t.release(2100);
    CHECK(! t.on());
    t.page({});
    CHECK(t.on());

    t.off();
    t.press(3000); // held into a page: what was there before the hold comes back
    t.page(true);
    t.release(3500);
    CHECK(t.on());
    t.page({});
    CHECK(! t.on());
}

void lostRelease()
{
    app::TrackMode t;
    t.press(0);
    t.letGo();
    CHECK(! t.on());
    t.release(1000);
    CHECK(! t.on());
}
} // namespace

int main()
{
    tapsAndHolds();
    pages();
    lostRelease();
    if (failures == 0)
        std::puts("track_mode_test: OK");
    return failures == 0 ? 0 : 1;
}
