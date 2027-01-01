// The input monitor (engine/Monitor.h): LINE IN into PHONES, faded, and nowhere else.
#include "engine/Monitor.h"

#include <cmath>
#include <cstdio>
#include <vector>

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

bool near(float a, float b)
{
    return std::fabs(a - b) < 1e-5f;
}

void routing()
{
    constexpr int n = 1024;
    std::vector<float> inL(n, 0.5f), inR(n, -0.25f), phonesL(n, 0.1f), phonesR(n, 0.1f);
    float gain = 0;
    // Off: PHONES keeps only the takes
    engine::monitorInto(inL.data(), inR.data(), phonesL.data(), phonesR.data(), n, false, gain);
    CHECK(gain == 0 && near(phonesL[500], 0.1f) && near(phonesR[500], 0.1f));
    // On: it fades in over kRampFrames, then LINE IN is added to the takes, each side to its own
    engine::monitorInto(inL.data(), inR.data(), phonesL.data(), phonesR.data(), n, true, gain);
    CHECK(near(phonesL[0], 0.1f + 0.5f / engine::kRampFrames) && phonesL[100] < 0.6f);
    CHECK(near(phonesL[500], 0.6f) && near(phonesR[500], -0.15f) && gain == 1.0f);
    // Off again: it fades out, and is gone after the ramp
    std::fill(phonesL.begin(), phonesL.end(), 0.0f);
    engine::monitorInto(inL.data(), inR.data(), phonesL.data(), nullptr, n, false, gain);
    CHECK(phonesL[0] > 0.49f && phonesL[engine::kRampFrames + 1] == 0.0f && gain == 0);
    // A mono input goes to both sides
    std::fill(phonesL.begin(), phonesL.end(), 0.0f);
    std::fill(phonesR.begin(), phonesR.end(), 0.0f);
    gain = 1;
    engine::monitorInto(inL.data(), nullptr, phonesL.data(), phonesR.data(), n, true, gain);
    CHECK(near(phonesL[10], 0.5f) && near(phonesR[10], 0.5f));
    // No input: nothing is written
    engine::monitorInto(nullptr, nullptr, phonesL.data(), phonesR.data(), n, true, gain);
    CHECK(near(phonesL[10], 0.5f));
}
// A source that changes under a loud sample leaves no step
void sourceChanges()
{
    constexpr int n = 1024;
    std::vector<float> a(n, 0.8f), b(n, -0.6f), l(4 * n), r(4 * n);
    engine::InputMonitor m;
    m.process(a.data(), nullptr, l.data(), r.data(), n, true);
    m.cut();
    m.process(b.data(), b.data(), l.data() + n, r.data() + n, 50, true); // again before the first fade is over
    m.cut();
    m.process(a.data(), a.data(), l.data() + n + 50, r.data() + n + 50, n, true);
    m.cut();
    m.process(nullptr, nullptr, l.data() + 2 * n + 50, r.data() + 2 * n + 50, n, false);
    float step = 0;
    for (std::size_t i = 1; i < l.size(); ++i)
        step = std::max({step, std::fabs(l[i] - l[i - 1]), std::fabs(r[i] - r[i - 1])});
    CHECK(step < 3.0f / engine::kRampFrames);
    CHECK(near(l[2 * n + 40], 0.8f) && l[3 * n + 40] == 0.0f);
}
// The takes leave PHONES for SAMPLING mode and come back, without a step
void takesFade()
{
    constexpr int n = 4096;
    std::vector<float> l(n, 0.5f), r(n, 0.5f);
    float gain = 1;
    engine::fadeTakes(l.data(), r.data(), 16, true, gain);
    CHECK(l[15] == 0.5f && gain == 1.0f);
    engine::fadeTakes(l.data(), r.data(), n, false, gain);
    CHECK(l[0] > 0.49f && l[engine::kRampFrames + 1] == 0.0f && r[n - 1] == 0.0f && gain == 0);
    std::fill(l.begin(), l.end(), 0.5f);
    engine::fadeTakes(l.data(), r.data(), n, true, gain);
    CHECK(l[0] < 0.01f && near(l[n - 1], 0.5f));
}
// The takes play the input `trip` frames ahead. With the monitor on, the takes in PHONES come out with the monitored
// input, frame for frame. Off, they keep the advance. The switch either way moves smoothly.
void alignment()
{
    constexpr int trip = 192, n = 8192;
    std::vector<float> input(n + trip), take(n), outL(n, 0.0f), outR(n, 0.0f);
    for (int i = 0; i < n + trip; ++i)
        input[static_cast<std::size_t>(i)] = std::sin(static_cast<float>(i) * 0.01f);
    for (int i = 0; i < n; ++i) // a take of the input, ahead by the round trip
        take[static_cast<std::size_t>(i)] = input[static_cast<std::size_t>(i + trip)];
    engine::PhonesAlign align;
    // Off: as they are, ahead
    align.process(take.data(), take.data(), outL.data(), outR.data(), 1024, false, trip);
    CHECK(near(outL[500], input[500 + trip]));
    // On: after the ramp, the takes line up with the input
    align.process(take.data() + 1024, take.data() + 1024, outL.data() + 1024, outR.data() + 1024, 4096, true, trip);
    bool lined = true;
    for (int i = 1024 + 2 * engine::kRampFrames + trip + 1; i < 1024 + 4096; ++i)
        lined = lined && near(outL[static_cast<std::size_t>(i)], input[static_cast<std::size_t>(i)]);
    CHECK(lined);
    // Off again
    align.process(take.data() + 5120, take.data() + 5120, outL.data() + 5120, outR.data() + 5120, n - 5120, false,
                  trip);
    CHECK(near(outL[7000], input[7000 + trip]));
    // No step anywhere larger than the tone's own and the crossfade's
    float most = 0;
    for (int i = 1; i < n; ++i)
        most = std::max(most, std::fabs(outL[static_cast<std::size_t>(i)] - outL[static_cast<std::size_t>(i - 1)]));
    CHECK(most < 0.02f);
}

// A hit heard just before the monitor comes on is not heard again, held back, and the takes then line up
void noHitTwice()
{
    constexpr int trip = 1536, n = 8192;
    std::vector<float> take(n, 0.0f), out(n, 0.0f);
    take[100] = 1;
    engine::PhonesAlign align;
    align.process(take.data(), take.data(), out.data(), nullptr, 120, false, trip);
    align.process(take.data() + 120, take.data() + 120, out.data() + 120, nullptr, n - 120, true, trip);
    int heard = 0;
    for (const float v : out)
        heard += v > 0.1f;
    CHECK(heard == 1 && out[100] == 1.0f);
}
} // namespace

int main()
{
    routing();
    sourceChanges();
    takesFade();
    alignment();
    noHitTwice();
    if (failures == 0)
        std::printf("monitor: all passed\n");
    return failures == 0 ? 0 : 1;
}
