// The build's sound (engine/Tension.h): nothing at the bottom, fewer lows at the top, and gone once it ends.
#include "engine/Tension.h"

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
            std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #x);                                                    \
            ++failures;                                                                                                \
        }                                                                                                              \
    } while (false)

constexpr double kRate = 44100;
struct Rig
{
    std::vector<float> floats = std::vector<float>(engine::kFxLineFloats);
    engine::Tension t;
    long at = 0;
    double hz = 60;
    Rig() { t.attach(floats.data()); }
    // The loudest sample out, and how far it went from what went in
    struct Out
    {
        float peak = 0, moved = 0;
    };
    Out run(int frames)
    {
        engine::FxClock clock;
        clock.perFrame = 2 / kRate; // 120 BPM
        Out out;
        for (int done = 0; done < frames; done += 64)
        {
            float l[64], r[64], was[64];
            for (int i = 0; i < 64; ++i)
                was[i] = l[i] = r[i] =
                    0.5f * static_cast<float>(std::sin(6.283185307 * hz * static_cast<double>(at++) / kRate));
            t.process(l, r, 64, clock, kRate);
            for (int i = 0; i < 64; ++i)
            {
                CHECK(std::isfinite(l[i]) && l[i] == r[i]);
                out.peak = std::max(out.peak, std::fabs(l[i]));
                out.moved = std::max(out.moved, std::fabs(l[i] - was[i]));
            }
        }
        return out;
    }
};

void sweep()
{
    Rig rig;
    CHECK(rig.t.idle() && rig.run(6400).moved == 0);
    rig.t.set(0);
    CHECK(rig.run(6400).moved == 0);
    rig.t.set(1);
    rig.run(44100);
    CHECK(rig.run(22050).peak < 0.1f); // the lows are gone
    rig.t.set(0);
    rig.run(88200);
    CHECK(rig.run(6400).moved < 0.05f); // back as it was
    rig.t.end();
    rig.run(128);
    CHECK(rig.t.idle() && rig.run(6400).moved == 0);
}

void loudTop()
{
    for (const double hz : {200.0, 1000.0, 4000.0, 10000.0})
    {
        Rig rig;
        rig.hz = hz;
        rig.t.set(1);
        CHECK(rig.run(5 * 44100).peak < 1.0f); // from half of full scale: the echo never runs away
    }
}
} // namespace

int main()
{
    sweep();
    loudTop();
    return failures == 0 ? 0 : 1;
}
