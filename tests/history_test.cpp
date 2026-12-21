// Host tests of the undo history (scripts/host-tests.sh): steps taken and gone back over, what could be redone lost
// to a new edit, the oldest steps let go first, and each asset held while a step keeps it.
#include "app/History.h"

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

// An asset the test lets go of at once: from then on only the history holds it.
app::PadTake take(app::AudioPool& pool, std::uint32_t id)
{
    std::vector<float> frames(2 * 100, 0.5f);
    app::PadTake t;
    t.asset = pool.add(frames.data(), 100);
    t.id = id;
    t.cutBeats = 4;
    t.cutFramesPerBeat = 25;
    return t;
}

// Frees what nothing holds, as the pool does each turn: no command is waiting and the engine reads nothing.
bool gone(app::AudioPool& pool, app::AudioPool::Handle h)
{
    engine::TakesSnapshot s;
    s.applied = 100;
    pool.collect(s);
    return pool.frames(h) == nullptr;
}

void steps()
{
    app::AudioPool pool;
    app::History h(pool);
    CHECK(h.undo() == nullptr && h.redo() == nullptr);
    app::Session one{};
    one[0] = take(pool, 1);
    CHECK(h.commit(one, 1) && ! h.commit(one, 1)); // the same session is no step
    pool.release(one[0].asset, 1);
    CHECK(! gone(pool, one[0].asset)); // the history holds it

    app::Session two = one;
    two[0].controls.cents = 300; // a knob turned
    CHECK(h.commit(two, 2) && h.undoSteps() == 2);
    const auto* back = h.undo();
    CHECK(back != nullptr && (*back)[0].controls.cents == 0 && h.current() == one && h.redoSteps() == 1);
    const auto* again = h.redo();
    CHECK(again != nullptr && (*again)[0].controls.cents == 300 && h.redoSteps() == 0);
    CHECK(h.undo() != nullptr && h.undo() != nullptr && h.current()[0].empty() && h.undo() == nullptr);

    // A new edit from the empty session: what could be redone is gone, and its audio with it
    app::Session three{};
    three[5] = take(pool, 2);
    CHECK(h.commit(three, 3) && h.redoSteps() == 0 && h.undoSteps() == 1);
    CHECK(gone(pool, one[0].asset));
    pool.release(three[5].asset, 3);
    h.clear(4);
    CHECK(gone(pool, three[5].asset) && h.current()[5].empty() && h.undoSteps() == 0);
}

// The oldest steps go first, what could be undone before what could be redone, and never the current session
void oldestFirst()
{
    app::AudioPool pool;
    app::History h(pool);
    std::vector<app::AudioPool::Handle> made;
    app::Session s{};
    for (std::uint32_t i = 1; i <= 3; ++i)
    {
        s[i] = take(pool, i);
        made.push_back(s[i].asset);
        CHECK(h.commit(s, i));
        pool.release(s[i].asset, i);
    }
    CHECK(h.undo() != nullptr); // the session with takes 1 and 2 is current, the one with take 3 could be redone
    CHECK(h.dropOldest(10) && h.dropOldest(10) && h.undoSteps() == 0 && h.redoSteps() == 1);
    CHECK(! gone(pool, made[0]) && ! gone(pool, made[2])); // take 1 is current, take 3 could be redone
    CHECK(h.dropOldest(10) && gone(pool, made[2]) && ! h.dropOldest(10));
    CHECK(! gone(pool, made[1]) && h.current()[2].id == 2);

    // At most kHistorySteps are kept
    for (std::uint32_t i = 0; i < app::kHistorySteps + 5; ++i)
    {
        s[0].controls.cents = static_cast<int>(i) + 1;
        CHECK(h.commit(s, 20 + i));
    }
    CHECK(h.undoSteps() == app::kHistorySteps);
}
} // namespace

int main()
{
    steps();
    oldestFirst();
    if (failures != 0)
        return 1;
    std::printf("history_test: ok\n");
    return 0;
}
