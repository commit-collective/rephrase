// The deck's track in PHONES (src/engine/TrackSound.h): it plays where the deck is, follows it, and goes round.
#include "engine/TrackSound.h"

#include <cmath>
#include <cstdio>
#include <memory>
#include <vector>

namespace
{
int failures = 0;
#define CHECK(cond)                                                                                                    \
    do                                                                                                                 \
    {                                                                                                                  \
        if (! (cond))                                                                                                  \
        {                                                                                                              \
            std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond);                                                 \
            ++failures;                                                                                                \
        }                                                                                                              \
    } while (0)

constexpr double kRate = 44100, kNsPerFrame = 1e9 / kRate;
constexpr int kPeriod = 64;

// A slow ramp, so a sample says which frame it is
constexpr double kSlope = 1.0 / (100 * kRate);
struct Rig
{
    std::unique_ptr<engine::TrackSound> sound = std::make_unique<engine::TrackSound>();
    double ns = 0;
    std::vector<float> l = std::vector<float>(kPeriod), r = l;
    Rig() { sound->prepare(); }
    void fill(std::int64_t frames)
    {
        std::vector<float> part;
        for (std::int64_t at = sound->range().to, end = at + frames; at < end; ++at)
        {
            part.push_back(static_cast<float>(static_cast<double>(at) * kSlope));
            part.push_back(-part.back());
        }
        sound->append(part.data(), part.size() / 2, 1.0f);
    }
    // The ms of the track heard at the end of `ms` more
    double play(double ms)
    {
        for (const double end = ns + ms * 1e6; ns < end; ns += kPeriod * kNsPerFrame)
        {
            std::fill(l.begin(), l.end(), 0.0f);
            r = l;
            sound->process(l.data(), r.data(), kPeriod, ns, kNsPerFrame);
        }
        CHECK(std::fabs(l.back() + r.back()) < 1e-4f);
        return static_cast<double>(l.back()) / kSlope / kRate * 1000;
    }
    void place(double ms, double speed = 1, double from = 0, double to = 0)
    {
        sound->place({1, static_cast<std::int64_t>(ns), ms, speed, from, to});
    }
};
// 16 bits of a ramp of 100 s are 3 ms each
bool near(double a, double b, double by = 6)
{
    if (std::fabs(a - b) <= by)
        return true;
    std::printf("%.2f is not %.2f\n", a, b);
    return false;
}

void follows()
{
    Rig g;
    g.place(1000);
    CHECK(g.play(20) == 0); // nothing read yet
    g.sound->restart(1, kRate, 22050);
    g.fill(10 * 44100);
    CHECK(near(g.play(480), 1500)); // where the deck is by now
    g.place(1500, 1.06);
    CHECK(near(g.play(1000), 2560));
    // A little off: it catches up without a jump
    g.place(2580, 1);
    CHECK(near(g.play(10), 2570));
    CHECK(near(g.play(7000), 9590)); // 5 ms more in each second and a half, up to 10
    // Another place in it at once
    g.place(4000);
    CHECK(near(g.play(100), 4100));
    // A deck that stops
    g.sound->place({});
    CHECK(g.play(20) == 0);
}

void ends()
{
    Rig g;
    g.sound->restart(1, kRate, 0);
    g.fill(44100);
    g.place(900);
    CHECK(near(g.play(50), 950));
    CHECK(g.play(100) == 0); // no more of it
    g.fill(44100);
    CHECK(near(g.play(50), 1100));
    g.sound->restart(2, kRate, 0); // another track
    CHECK(g.play(5) == 0);
}

void round()
{
    Rig g;
    g.sound->restart(1, kRate, 0);
    g.fill(5 * 44100);
    g.place(1900, 1, 1000, 2000);
    CHECK(near(g.play(50), 1950));
    CHECK(near(g.play(100), 1050));
    CHECK(near(g.play(5000), 1050)); // five rounds on
    // The level holds over the seam
    float least = 1, most = 0;
    for (int i = 0; i < 2000; ++i)
    {
        g.play(1.0);
        for (const float x : g.l)
        {
            least = std::min(least, x);
            most = std::max(most, x);
        }
    }
    CHECK(static_cast<double>(least) / kSlope / kRate > 0.99 && static_cast<double>(most) / kSlope / kRate < 2.01);
}

void keeps()
{
    Rig g;
    g.sound->restart(3, kRate, 1000);
    for (int i = 0; i < 60; ++i)
        g.fill(44100);
    const auto r = g.sound->range();
    CHECK(r.id == 3 && r.to == 1000 + 60 * 44100);
    CHECK(r.to - r.from == static_cast<std::int64_t>(engine::TrackSound::kFrames));
}
} // namespace

int main()
{
    follows();
    ends();
    round();
    keeps();
    std::printf(failures == 0 ? "track_sound_test: ok\n" : "track_sound_test: %d failed\n", failures);
    return failures == 0 ? 0 : 1;
}
