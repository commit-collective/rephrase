// The build on the strip and what is stacked for its drop (app/BuildStrip.h).
#include "app/BuildStrip.h"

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

void letGoDrops()
{
    app::BuildStrip b;
    CHECK(! b.active() && ! b.lift());
    b.touch(0); // the bottom only stacks
    CHECK(b.active() && b.amount() == 0);
    b.touch(500);
    CHECK(b.amount() == 1);
    CHECK(b.lift());
    b.end();
    CHECK(! b.active() && b.amount() == 0);
}

void holdKeepsIt()
{
    app::BuildStrip b;
    b.touch(64);
    CHECK(! b.hold() && b.latched());
    CHECK(! b.lift() && b.active() && b.amount() > 0.5f);
    b.touch(100); // back on it
    CHECK(b.hold());
    b.end();
    b.touch(110); // the finger is still there: no new build until it lifts
    CHECK(! b.active() && ! b.lift());
    b.touch(10);
    CHECK(b.active());
}

void endedUnderTheFinger()
{
    app::BuildStrip b;
    b.touch(64);
    b.end(); // STOP
    b.touch(70);
    CHECK(! b.active() && ! b.lift());
    b.touch(70);
    CHECK(b.active());
}

void stack()
{
    app::BuildStrip b;
    CHECK(! b.hold() && b.active());
    b.stackPad(2, false);
    b.stackPad(5, true);
    CHECK((b.stack() == app::DropStack{(1u << 2) | (1u << 5), 1u << 2, -1}));
    b.stackPad(2, false);
    CHECK((b.stack() == app::DropStack{1u << 5, 0, -1}));
    b.stackSnapshot(3); // the last kind stays
    CHECK((b.stack() == app::DropStack{0, 0, 3}));
    b.stackSnapshot(3);
    CHECK(b.stack() == app::DropStack{});
    b.stackSnapshot(4);
    b.stackPad(0, false);
    CHECK((b.end() == app::DropStack{1, 1, -1}));
    CHECK(b.stack() == app::DropStack{});
}

void missedLift()
{
    app::BuildStrip b;
    CHECK(! b.lost());
    b.touch(50);
    b.stackPad(1, false);
    CHECK(b.lost() && ! b.active() && b.stack() == app::DropStack{});
    b.touch(50);
    CHECK(! b.hold());
    CHECK(! b.lost() && b.active());
}

void lamps()
{
    CHECK(app::buildStripLamps(0)[0] && ! app::buildStripLamps(0)[1]);
    CHECK(app::buildStripLamps(1)[7]);
}
} // namespace

int main()
{
    letGoDrops();
    holdKeepsIt();
    endedUnderTheFinger();
    stack();
    missedLift();
    lamps();
    return failures == 0 ? 0 : 1;
}
