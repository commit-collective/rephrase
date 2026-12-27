// Host tests of the undo history (scripts/host-tests.sh): steps taken and gone back over, what could be redone lost
// to a new edit, the oldest steps let go first, and each asset held while a step keeps it.
#include "app/History.h"
#include "app/SnapshotMap.h"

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
    // A step proposed and called off costs none of them, one that landed the oldest
    const app::Session was = s;
    s[0].controls.cents = -1;
    CHECK(h.propose(s, 200) && ! h.amend(was, 201, 0) && h.undoSteps() == app::kHistorySteps);
    CHECK(h.propose(s, 202) && h.undoSteps() == app::kHistorySteps + 1);
    h.landed(203);
    CHECK(h.undoSteps() == app::kHistorySteps && h.current() == s);
}

// A snapshot stored is a step. Its takes stay while it holds them, after the steps and the pads let them go, and go
// with the last step that has it.
void snapshots()
{
    app::AudioPool pool;
    app::History h(pool);
    app::Session s{};
    s[0] = take(pool, 1);
    CHECK(h.commit(s, 1));
    pool.release(s[0].asset, 1);
    const auto first = s[0].asset;
    app::Snapshot snap;
    snap.pads = s;
    snap.main = 1;
    CHECK(h.store(3, snap, 2) && ! h.store(3, snap, 2) && h.snapshots()[3] != nullptr && h.snapshots()[3]->main == 1);
    CHECK(h.holding() == 0); // its take is on the pads
    app::Session empty{};
    CHECK(h.commit(empty, 3) && h.holding() == 1u << 3);
    // The same takes in the last slot too, a step of its own
    CHECK(h.store(app::kSnapshots - 1, app::Snapshot(*h.snapshots()[3]), 3));
    CHECK(h.holding() == (std::uint64_t{1} << 3 | std::uint64_t{1} << (app::kSnapshots - 1)));
    CHECK(h.undo() != nullptr && h.snapshots()[app::kSnapshots - 1] == nullptr);
    while (h.dropOldest(10))
        ;
    CHECK(! gone(pool, first) && h.snapshots()[3] != nullptr); // only the snapshot holds it

    // Undone, the snapshot goes back too: stored again, then the store undone and the step let go
    app::History g(pool);
    s[1] = take(pool, 2);
    const auto second = s[1].asset;
    snap.pads = s;
    CHECK(g.store(0, snap, 4));
    pool.release(second, 4);
    CHECK(g.undo() != nullptr && g.snapshots()[0] == nullptr && g.redoSteps() == 1);
    app::Session edited{};
    edited[5].controls.cents = 100;                   // any edit
    CHECK(g.commit(edited, 5) && gone(pool, second)); // the store could no longer be redone
    CHECK(! gone(pool, first));                       // h's snapshot still holds it
    h.clear(20);
    CHECK(gone(pool, first) && h.snapshots()[3] == nullptr);
}

// The pads a step launched stay with it through undo and redo
void launches()
{
    app::AudioPool pool;
    app::History h(pool);
    app::Session s{};
    s[0].controls.cents = 1;
    CHECK(h.commit(s, 1, 0b10) && h.launched() == 0b10);
    s[0].controls.cents = 2;
    CHECK(h.commit(s, 2) && h.launched() == 0);
    CHECK(h.undo() != nullptr && h.launched() == 0b10);
    CHECK(h.undo() != nullptr && h.launched() == 0);
    CHECK(h.redo() != nullptr && h.launched() == 0b10);
    CHECK(h.commit(s, 3, 0b100) && h.undoSteps() == 2 && h.launched() == 0b100); // no pad differs
    CHECK(h.undo() != nullptr && h.launched() == 0b10);
}

// What is added while the pads wait goes into the same step, and nothing is left of a step called off
void amends()
{
    app::AudioPool pool;
    app::History h(pool);
    app::Session one{};
    one[0] = take(pool, 1);
    CHECK(h.commit(one, 1));
    app::Session two = one;
    two[0].controls.stems = 1;
    CHECK(h.commit(two, 2, 0b1));
    two[0].controls.stems = 3;
    CHECK(h.amend(two, 3, 0b1) && h.undoSteps() == 2 && h.current() == two && h.launched() == 0b1);
    CHECK(h.undo() != nullptr && h.current() == one);
    CHECK(h.redo() != nullptr && h.current() == two && h.launched() == 0b1);
    CHECK(h.amend(two, 4, 0) && h.undoSteps() == 2 && h.launched() == 0);
    CHECK(! h.amend(one, 5, 0) && h.undoSteps() == 1 && h.current() == one);
    // Each step let go gives back what it held, no more and no less
    CHECK(! gone(pool, one[0].asset));
    h.clear(6);
    CHECK(! gone(pool, one[0].asset));
    pool.release(one[0].asset, 6);
    CHECK(gone(pool, one[0].asset));
}
// What could be redone comes back when a proposed step is called off, and goes once it landed
void proposes()
{
    app::AudioPool pool;
    app::History h(pool);
    app::Session one{}, two{}, other{};
    one[0] = take(pool, 1);
    two[0] = take(pool, 2);
    other[0] = take(pool, 3);
    CHECK(h.commit(one, 1) && h.commit(two, 2));
    pool.release(two[0].asset, 2);
    CHECK(h.undo() != nullptr && h.current() == one && h.redoSteps() == 1);
    CHECK(! h.propose(one, 3) && h.redoSteps() == 1); // nothing changes
    CHECK(h.propose(other, 3) && h.redoSteps() == 0 && h.undoSteps() == 2 && ! gone(pool, two[0].asset));
    CHECK(! h.amend(one, 4, 0) && h.redoSteps() == 1 && h.undoSteps() == 1);
    CHECK(h.redo() != nullptr && h.current() == two && h.undo() != nullptr);
    // Another in its place, and then that one called off
    CHECK(h.propose(other, 5));
    other[0].controls.cents = 100;
    CHECK(h.amend(other, 6, 0) && h.redoSteps() == 0 && ! gone(pool, two[0].asset));
    CHECK(! h.amend(one, 7, 0) && h.redoSteps() == 1);
    // In: they are gone, and so is their audio
    CHECK(h.propose(other, 8));
    h.landed(8);
    CHECK(gone(pool, two[0].asset) && ! h.amend(one, 9, 0) && h.redoSteps() == 0);
    // Memory runs short while one waits: they go after what could be undone
    CHECK(h.commit(other, 10) && h.undo() != nullptr);
    CHECK(h.propose(app::Session{}, 11) && h.dropOldest(12) && h.dropOldest(12) && h.dropOldest(12));
    CHECK(! h.dropOldest(12) && h.undoSteps() == 0 && h.redoSteps() == 0);
    h.clear(13);
    pool.release(one[0].asset, 13);
    pool.release(other[0].asset, 13);
    CHECK(gone(pool, one[0].asset) && gone(pool, other[0].asset));
}
// The pads followed are no step. An arrangement is one, holds its takes, and comes and goes with undo and redo.
void arrangements()
{
    app::AudioPool pool;
    app::History h(pool);
    app::Session s{};
    s[0] = take(pool, 1);
    const auto first = s[0].asset;
    CHECK(h.commit(s, 1));
    pool.release(first, 1);
    s[0].controls.cents = 100;
    h.follow(s, 2);
    CHECK(h.undoSteps() == 1 && h.current() == s && ! h.commit(s, 2));

    auto a = std::make_shared<app::Arrangement>();
    a->takes.push_back(take(pool, 2));
    const auto second = a->takes[0].asset;
    h.arrange(a, 3);
    a.reset();
    pool.release(second, 3);
    CHECK(h.undoSteps() == 2 && h.arrangement() != nullptr && h.arrangementHolds() && h.current() == s);
    CHECK(h.undo() != nullptr && h.arrangement() == nullptr && ! gone(pool, second));
    CHECK(h.redo() != nullptr && h.arrangement() != nullptr);
    h.arrange(nullptr, 4);
    CHECK(h.arrangement() == nullptr && ! gone(pool, second)); // an undo can bring it back
    h.clear(5);
    CHECK(gone(pool, first) && gone(pool, second));
}
// The same content has the same revision after an undo and a redo, and a launch alone does not change it
void revisions()
{
    app::AudioPool pool;
    app::History h(pool);
    CHECK(app::holdsNothing(h.current(), h.snapshots(), h.arrangement()));
    app::Session s{};
    s[0] = take(pool, 1);
    CHECK(h.commit(s, 1));
    pool.release(s[0].asset, 1);
    const auto one = h.revision();
    CHECK(one != 0 && ! app::holdsNothing(h.current(), h.snapshots(), h.arrangement()));
    CHECK(h.commit(s, 2, 1) && h.revision() == one);
    CHECK(h.store(3, app::Snapshot{s, 1}, 3));
    const auto stored = h.revision();
    CHECK(stored != one && h.undo() != nullptr && h.revision() == one);
    CHECK(h.redo() != nullptr && h.revision() == stored);
    auto turned = s;
    turned[0].controls.cents = 100;
    CHECK(h.propose(turned, 4) && h.revision() != stored);
    CHECK(h.amend(s, 5, 1) && h.revision() == stored); // called off, but for its launch
    CHECK(h.amend(turned, 6, 1) && h.revision() != stored);
    CHECK(! h.amend(s, 7, 0) && h.revision() == stored);
    CHECK(h.commit(turned, 8));
    const auto edited = h.revision();
    CHECK(h.undo() != nullptr && h.commit(turned, 9) && h.revision() != edited); // done again, it is another edit
    CHECK(h.remove(3, 10) && h.revision() != stored);
    h.clear(11);
}

// The map of a snapshot against what MAIN plays
void snapshotMap()
{
    std::array<engine::TakeInfo, engine::kTakes> now{};
    app::Snapshot snapshot;
    for (std::size_t i = 0; i < 4; ++i)
    {
        now[i].state = engine::TakeState::Playing;
        now[i].id = snapshot.pads[i].id = static_cast<std::uint32_t>(i) + 1;
        now[i].onMain = i != 3;
    }
    snapshot.pads[1].id = 9;      // another take on the pad
    snapshot.main = 1u | 2u | 8u; // pad 3 is not in it, pad 4 is not on MAIN yet
    now[0].stopWait = true;       // heard until its bar
    now[2].switching = true;      // and so is this
    const auto cell = app::snapshotCell(snapshot, now);
    CHECK(cell.stored && cell.stays == 1u && cell.comesIn == (2u | 8u) && cell.goesOut == 4u);
    now[2].clearing = true;
    CHECK(app::snapshotCell(snapshot, now).goesOut == 0);
}
} // namespace

int main()
{
    snapshotMap();
    revisions();
    arrangements();
    steps();
    launches();
    amends();
    proposes();
    oldestFirst();
    snapshots();
    if (failures != 0)
        return 1;
    std::printf("history_test: ok\n");
    return 0;
}
