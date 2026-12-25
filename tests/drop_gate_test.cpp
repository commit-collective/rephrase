// What waits for a drop (app/DropGate.h) and the effect the strip plays (app/StripFx.h).
#include "app/DropGate.h"
#include "app/StripFx.h"

#include <cstdio>

namespace
{
int failures = 0;
#define CHECK(x)                                                                                                       \
    do                                                                                                                 \
    {                                                                                                                  \
        if (! (x))                                                                                                     \
        {                                                                                                              \
            std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #x);                                                    \
            ++failures;                                                                                                \
        }                                                                                                              \
    } while (false)

void stack()
{
    app::DropGate g;
    CHECK(! g.on());
    g.open();
    CHECK(g.on() && g.stack() == app::DropStack{});
    g.stackPad(2, false);
    g.stackPad(5, true);
    g.stackFxOff();
    CHECK((g.stack() == app::DropStack{(1u << 2) | (1u << 5), 1u << 2, -1, true}));
    g.stackPad(2, false);
    CHECK((g.stack() == app::DropStack{1u << 5, 0, -1, true}));
    g.stackSnapshot(3); // the last kind stays, and the effect with either
    CHECK((g.stack() == app::DropStack{0, 0, 3, true}));
    g.stackSnapshot(3);
    g.stackFxOff();
    CHECK(g.stack() == app::DropStack{});
    g.stackSnapshot(4);
    g.stackPad(0, false);
    CHECK((g.close() == app::DropStack{1, 1, -1, false}));
    CHECK(! g.on() && g.stack() == app::DropStack{});
}

void strip()
{
    app::StripFx s;
    CHECK(! s.playing() && ! s.lift(false));
    CHECK(s.touch(0) && s.playing() && s.percent() == 0);
    CHECK(s.touch(500) && s.percent() == 100);
    s.level(20); // the finger has it
    CHECK(s.percent() == 100);
    CHECK(s.lift(false) && ! s.playing());
}

void stripStays()
{
    app::StripFx s;
    s.touch(64);
    CHECK(! s.lift(true) && s.playing() && s.percent() == 50);
    s.level(20);
    CHECK(s.percent() == 20);
    s.touch(100);
    s.end(); // the drop, under the finger: nothing new until it lifts
    CHECK(! s.playing() && ! s.touch(110) && ! s.playing());
    CHECK(! s.lift(false));
    CHECK(s.touch(10) && s.playing());
}

void lamps()
{
    CHECK(app::stripFxLamps(0)[0] && ! app::stripFxLamps(0)[1]);
    CHECK(app::stripFxLamps(100)[7]);
}
} // namespace

int main()
{
    stack();
    strip();
    stripStays();
    lamps();
    return failures == 0 ? 0 : 1;
}
