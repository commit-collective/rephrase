// How long MAIN heard a take, the pad that gives way, and the variation of a take (app/Wear.h, app/Vary.h).
#include "app/Vary.h"
#include "app/Wear.h"

#include <cmath>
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

void heard()
{
    app::Wear w;
    app::Wear::Heard take{7};
    w.update(3, take, true, 100, 0);
    w.update(3, take, false, 100, 0); // off MAIN: not heard
    CHECK(w.beats(3) == 100 && ! w.stale(3));
    w.update(3, take, true, 28, 0);
    CHECK(w.stale(3));
    take.groove.pick[0] = 2; // sounds new
    w.update(3, take, true, 4, 0);
    CHECK(w.beats(3) == 4);
    w.update(5, {9}, true, 8, 0);
    CHECK(w.most((1u << 3) | (1u << 5)) == 5 && w.most(1u << 3) == 3 && w.most(0) == -1);
}

// The bars a count shows as the master goes from `from` beats into a bar, 64 steps a beat, for `beats`
float after(app::Wear& w, float from, float beats, float late = 0)
{
    for (int i = 1; i <= static_cast<int>(beats * 64); ++i)
        w.update(0, {7}, true, 1.0f / 64, std::fmod(from + static_cast<float>(i) / 64 - (i % 9 == 0 ? late : 0), 4.0f));
    return w.beats(0);
}

void onTheBar()
{
    app::Wear early, late, jitter;
    CHECK(after(early, 1, 2.5f) == 3.5f && after(early, 3.5f, 1) == 4.5f); // counted from the bar it began in
    CHECK(after(late, 3, 0.5f) == 0 && after(late, 3.5f, 1) == 0.5f);      // from the one that comes
    float last = 0;
    for (int bar = 0; bar < 8; ++bar)
    {
        const float now = after(jitter, 0, 4, 0.02f); // a beat that comes a little late does not count back
        CHECK(now >= last && std::fabs(now - 4 * static_cast<float>(bar + 1)) < 0.05f);
        last = now;
    }
}

void givesWay()
{
    using S = engine::TakeState;
    std::array<engine::TakeInfo, engine::kTakes> t{};
    const app::PadPage page;
    app::Wear w;
    for (std::size_t i = 0; i < t.size(); ++i)
    {
        t[i].state = S::Playing;
        t[i].id = static_cast<std::uint32_t>(100 - i);
        t[i].onMain = true;
    }
    CHECK(app::padToReuse(t, page, w, 0, 0) == -1); // all are heard
    t[1].onMain = t[4].onMain = t[6].onMain = false;
    CHECK(app::padToReuse(t, page, w, 0, 0) == 6); // the oldest
    w.update(1, {99}, true, 10, 2);
    CHECK(app::padToReuse(t, page, w, 0, 0) == 1);                     // heard longest
    CHECK(app::padToReuse(t, page, w, (1u << 1) | (1u << 6), 0) == 4); // the one no snapshot has
    CHECK(app::padToReuse(t, page, w, 0, 1u << 1) == 6);
    t[6].inPhones = true;
    CHECK(app::padToReuse(t, page, w, 0, 1u << 1) == 4);
    t[4].startWait = true;
    CHECK(app::padToReuse(t, page, w, 0, 1u << 1) == 6); // in the headphones: the last to go
    t[6].startWait = true;
    CHECK(app::padToReuse(t, page, w, 0, 1u << 1) == -1);
}

void vary()
{
    engine::Groove g;
    for (std::uint32_t roll = 0; roll < 5000; ++roll)
    {
        const auto to = app::varied(g, roll * 2654435761u >> 7);
        int on = 0, changed = 0;
        for (std::size_t i = 0; i < to.pick.size(); ++i)
        {
            CHECK(to.pick[i] <= engine::kGroovePicks);
            on += to.pick[i] != 0 ? 1 : 0;
            changed += to.pick[i] != g.pick[i] && to.pick[i] != 0 ? 1 : 0;
        }
        CHECK(on >= 1 && on <= 2 && changed == 1);
        g = to;
    }
}
} // namespace

int main()
{
    heard();
    onTheBar();
    givesWay();
    vary();
    return failures == 0 ? 0 : 1;
}
