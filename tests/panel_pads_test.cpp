// The DJS-1000's pads (platform/imx6/io/PanelCodec.h): a hit is instant, and a reading that drops for a moment under
// a finger is not a second tap
#include "platform/imx6/io/PanelCodec.h"

#include <array>
#include <cstdio>
#include <vector>

namespace
{
using namespace platform::imx6::io;
using Kind = hal::ControlEvent::Kind;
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

constexpr std::int64_t kFrameNs = 3'000'000;

struct Unit
{
    PanelDecoder decoder;
    std::int64_t now = kFrameNs;
    int presses = 0, releases = 0;

    Unit()
    {
        DecoderConfig c;
        c.djs1000 = true;
        decoder.configure(c);
        frames(1, 0, 0);
        presses = releases = 0;
    }

    // Pad 1 reads this for n frames
    void frames(int n, int pressure, int contact)
    {
        std::array<std::uint8_t, kFrameBytes> f{};
        const auto put = [&f](int at, int v)
        {
            f.at(static_cast<std::size_t>(at)) = static_cast<std::uint8_t>(v & 0xff);
            f.at(static_cast<std::size_t>(at) + 1) = static_cast<std::uint8_t>(v >> 8);
        };
        put(djs1000::kPadPressureOffset, pressure);
        put(djs1000::kPadContactOffset, contact);
        for (int i = 0; i < n; ++i, now += kFrameNs)
        {
            EventBatch out;
            decoder.decode(f.data(), now, out);
            for (int k = 0; k < out.count; ++k)
                if (const auto& e = out.events[static_cast<std::size_t>(k)]; e.control == hal::pad(1))
                {
                    presses += e.kind == Kind::Press ? 1 : 0;
                    releases += e.kind == Kind::Release ? 1 : 0;
                }
        }
    }
};
} // namespace

int main()
{
    { // One tap: the hit in its first frame, let go once it read so for 12 ms
        Unit u;
        u.frames(1, 400, 200);
        CHECK(u.presses == 1 && u.releases == 0);
        u.frames(10, 400, 200);
        u.frames(4, 0, 0);
        CHECK(u.releases == 0);
        u.frames(1, 0, 0);
        CHECK(u.presses == 1 && u.releases == 1 && u.decoder.padDips() == 0);
    }
    { // A dip under the finger is not a second tap
        Unit u;
        u.frames(5, 200, 200);
        u.frames(2, 60, 200);
        u.frames(5, 200, 200);
        CHECK(u.presses == 1 && u.releases == 0 && u.decoder.padDips() == 1);
    }
    { // The contact drops out while the finger still presses
        Unit u;
        u.frames(5, 400, 200);
        u.frames(20, 400, 0);
        CHECK(u.presses == 1 && u.releases == 0);
        u.frames(5, 100, 0);
        CHECK(u.releases == 1);
    }
    { // Two real taps, 30 ms apart
        Unit u;
        u.frames(10, 400, 200);
        u.frames(10, 0, 0);
        u.frames(10, 400, 200);
        u.frames(10, 0, 0);
        CHECK(u.presses == 2 && u.releases == 2);
    }
    std::printf("panel pads: %s\n", failures == 0 ? "ok" : "FAILED");
    return failures == 0 ? 0 : 1;
}
