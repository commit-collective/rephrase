// Rephrase's two modes (app/Modes.h): what an empty pad and LIVE SAMPLING do in each.
#include "app/Modes.h"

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
} // namespace

int main()
{
    pads();
    samplingButton();
    if (failures == 0)
        std::printf("modes: all passed\n");
    return failures == 0 ? 0 : 1;
}
