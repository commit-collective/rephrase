// The input monitor (engine/Monitor.h): LINE IN into PHONES, faded, and nowhere else.
#include "engine/Monitor.h"

#include <cmath>
#include <cstdio>
#include <vector>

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

bool near(float a, float b) { return std::fabs(a - b) < 1e-5f; }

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
} // namespace

int main()
{
    routing();
    if (failures == 0)
        std::printf("monitor: all passed\n");
    return failures == 0 ? 0 : 1;
}
