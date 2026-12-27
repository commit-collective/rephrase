// One stem of each type on MAIN at a time (app/StemSwap.h)
#include "app/StemSwap.h"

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
    } while (false)

using app::pressStem;
using app::StemPress;
using engine::kAllStems;
using engine::Stem;
using engine::stemBit;

constexpr auto kNoDrums = static_cast<engine::StemMask>(kAllStems & ~stemBit(Stem::Drums));

// Takes 0 to 3, all but take 3 split, and take 0 on MAIN
app::StemPads pads()
{
    app::StemPads p;
    p.on.fill(kAllStems);
    p.split = 0b0111;
    p.main = p.heard = 0b0001;
    return p;
}

void onMain()
{
    auto p = pads();
    p.main = p.heard = 0b1011;
    p.on[1] = 0;
    const auto to = pressStem(p, 1, Stem::Drums, StemPress::Swap);
    CHECK(to.on[1] == stemBit(Stem::Drums) && to.on[0] == kNoDrums && to.main == p.main);
    CHECK(to.on[2] == kAllStems); // not on MAIN
    CHECK(to.on[3] == kAllStems); // not split
    const auto off = pressStem(to, 1, Stem::Drums, StemPress::Swap);
    CHECK(off.on[1] == 0 && off.on[0] == kNoDrums && off.main == p.main); // silent, still on MAIN
}

void launches()
{
    const auto to = pressStem(pads(), 1, Stem::Drums, StemPress::Swap);
    CHECK(to.on[1] == stemBit(Stem::Drums) && to.on[0] == kNoDrums && to.main == 0b0011 && to.heard == 0b0001);
    // Another stem joins it before it starts, and with none left the launch is off
    const auto two = pressStem(to, 1, Stem::Bass, StemPress::Swap);
    CHECK(two.on[1] == (stemBit(Stem::Drums) | stemBit(Stem::Bass)) && two.main == 0b0011);
    CHECK(two.on[0] == (stemBit(Stem::Vocals) | stemBit(Stem::Other)));
    CHECK(pressStem(to, 1, Stem::Drums, StemPress::Swap).main == 0b0001);
}

void adds()
{
    auto p = pads();
    auto to = pressStem(p, 1, Stem::Drums, StemPress::Add); // comes in, and take 0 keeps its drums
    CHECK(to.on[1] == stemBit(Stem::Drums) && to.on[0] == kAllStems && to.main == 0b0011);
    CHECK(pressStem(to, 1, Stem::Drums, StemPress::Add).main == p.main); // and is called off again
    p.main = p.heard = 0b0011;
    to = pressStem(p, 1, Stem::Drums, StemPress::Add);
    CHECK(to.on[1] == kNoDrums && to.on[0] == kAllStems && to.main == p.main);
}

void quiet()
{
    auto p = pads();
    auto to = pressStem(p, 1, Stem::Drums, StemPress::Quiet);
    CHECK(to.on[1] == kNoDrums && to.on[0] == kAllStems && to.main == p.main);
    p.main = p.heard = 0b0011;
    p.on[1] = 0;
    to = pressStem(p, 1, Stem::Drums, StemPress::Quiet); // both play their drums
    CHECK(to.on[1] == stemBit(Stem::Drums) && to.on[0] == kAllStems);
}
} // namespace

int main()
{
    onMain();
    launches();
    adds();
    quiet();
    if (failures != 0)
        return 1;
    std::printf("stem_swap_test: ok\n");
    return 0;
}
