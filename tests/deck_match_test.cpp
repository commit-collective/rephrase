// Which deck LINE IN plays (app/DeckMatch.h), on made up waveforms.
#include "app/DeckMatch.h"
#include "link/Analysis.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <random>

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

// A track with a kick on every beat of 128 BPM, and mids and highs of its own
prolink::TrackWave track(unsigned seed)
{
    std::mt19937 random(seed);
    std::uniform_int_distribution<int> any(0, 200);
    prolink::TrackWave w;
    w.perSecond = 150;
    w.detailed = true;
    int mid = 0, high = 0;
    for (int i = 0; i < 150 * 60; ++i)
    {
        const double beat = i / 150.0 * 128 / 60;
        const double at = beat - std::floor(beat);
        if (i % 18 == 0)
        {
            mid = any(random);
            high = any(random);
        }
        base::WaveColumn c;
        c.low = static_cast<std::uint8_t>(230 * std::exp(-at * 6));
        c.mid = static_cast<std::uint8_t>(mid);
        c.high = static_cast<std::uint8_t>(high);
        c.level = std::max({c.low, c.mid, c.high});
        w.columns.push_back(c);
    }
    return w;
}

struct Mix
{
    const prolink::TrackWave* wave = nullptr;
    double gain = 0, low = 1; // the fader, and the low EQ
};

// What a mixer sends of the two tracks up to `endMs`
app::WaveHistory mixed(const std::array<Mix, 2>& mix, double endMs, double lateMs = 0)
{
    app::WaveHistory h;
    for (int i = 0; i < 900; ++i)
    {
        const double ms = endMs - lateMs - (900 - i) * app::WaveHistory::kColumnMs;
        const auto at = static_cast<std::size_t>(std::max(0.0, ms * 150 / 1000));
        double low = 0, mid = 0, high = 0;
        for (const auto& m : mix)
            if (m.wave != nullptr)
            {
                const auto& c = m.wave->columns[at];
                low += std::pow(m.gain * m.low * c.low, 2);
                mid += std::pow(m.gain * c.mid, 2);
                high += std::pow(m.gain * c.high, 2);
            }
        const auto byte = [](double p) { return static_cast<std::uint8_t>(std::min(255.0, std::sqrt(p))); };
        base::WaveColumn c;
        c.low = byte(low);
        c.mid = byte(mid);
        c.high = byte(high);
        c.level = std::max({c.low, c.mid, c.high});
        h.push(c);
    }
    return h;
}

std::array<app::DeckClock, 4> playing(const prolink::TrackWave& one, const prolink::TrackWave& two, double atMs)
{
    std::array<app::DeckClock, 4> decks{};
    decks[0].number = 1;
    decks[0].wave = &one;
    decks[1].number = 2;
    decks[1].wave = &two;
    for (auto* d : {&decks[0], &decks[1]})
    {
        d->playing = true;
        d->positionMs = atMs;
    }
    return decks;
}

void matches()
{
    const auto one = track(1), two = track(2);
    const double atMs = 30000;
    const auto decks = playing(one, two, atMs);
    using M = app::DeckMatch;
    auto s = M::shares(mixed({{{&one, 0.8}, {}}}, atMs), decks);
    CHECK(s[0] > 0.8 && s[1] < 0.1);
    s = M::shares(mixed({{{&two, 0.3}, {}}}, atMs, 15), decks); // quieter, and 15 ms late
    CHECK(s[1] > 0.5 && s[0] < 0.2);
    s = M::shares(mixed({{{&one, 0.7, 0.05}, {&two, 0.2}}}, atMs), decks); // its bass cut
    CHECK(s[0] > 0.5 && s[0] > 2 * s[1]);
    s = M::shares(mixed({{{&one, 0.25}, {&two, 0.6}}}, atMs), decks);
    CHECK(s[1] > 0.5 && s[1] > 2 * s[0]);
    s = M::shares(mixed({{{&one, 0.02}, {}}}, atMs), decks); // next to silent
    CHECK(s[0] == 0 && s[1] == 0);
    auto still = decks;
    still[0].playing = false; // a deck that stands still is not what is heard
    s = M::shares(mixed({{{&one, 0.8}, {}}}, atMs), still);
    CHECK(s[0] == 0);
}

void changes()
{
    const auto one = track(1), two = track(2);
    const auto decks = playing(one, two, 30000);
    const auto hearsOne = mixed({{{&one, 0.8}, {}}}, 30000), hearsTwo = mixed({{{&two, 0.8}, {}}}, 30000);
    app::DeckMatch m;
    CHECK(m.deck() == 0);
    double now = 1000;
    for (int i = 0; i < 3; ++i, now += 250)
        m.look(now, hearsOne, decks);
    CHECK(m.deck() == 1);
    m.look(now, hearsTwo, decks); // once is not enough
    CHECK(m.deck() == 1);
    m.look(now + 10, hearsTwo, decks); // too soon to look again
    m.look(now + 20, hearsTwo, decks);
    CHECK(m.deck() == 1);
    for (int i = 0; i < 2; ++i)
        m.look(now += 250, hearsTwo, decks);
    CHECK(m.deck() == 2);
    for (int i = 0; i < 3; ++i)
        m.look(now += 250, app::WaveHistory{}, decks); // nothing on LINE IN
    CHECK(m.deck() == 0);
}
} // namespace

int main()
{
    matches();
    changes();
    if (failures == 0)
        std::printf("deck match: ok\n");
    return failures == 0 ? 0 : 1;
}
