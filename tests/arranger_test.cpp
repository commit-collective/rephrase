// Host tests of the arrangement (scripts/host-tests.sh): recorded from what the pads do, played back on its beats,
// recorded over as it plays, and its takes held while something keeps it.
#include "app/Arranger.h"
#include "app/History.h"
#include "gui/screens/home/HomeView.h"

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

constexpr std::uint32_t kAll = 0xffff;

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

// The pads as they go, looked at each hundredth of a beat, a launch seen a little after its beat
struct Rig
{
    app::AudioPool pool;
    app::Arranger arranger{pool};
    app::Arranger::Live live{{}, 0, kAll};
    double now = 0;

    void until(double beat)
    {
        for (; now < beat; now += 0.01)
            arranger.capture(now, live);
    }
    // What the arrangement asks for is done at once, as the engine does it on the beat
    std::vector<app::Arranger::Due> play(const app::Arrangement& a, double beat)
    {
        std::vector<app::Arranger::Due> all;
        for (; now < beat; now += 0.01)
        {
            arranger.capture(now, live);
            auto d = arranger.due(a, now, kAll);
            if (d.launches != 0 || d.knobs != 0 || d.round || d.ended)
                all.push_back(d);
        }
        return all;
    }
};

std::shared_ptr<const app::Arrangement> recordedOne(Rig& r)
{
    r.live.pads[0] = take(r.pool, 1);
    r.live.pads[1] = take(r.pool, 2);
    r.live.pads[2] = take(r.pool, 3); // never on MAIN
    r.live.main = 1;
    r.now = 9.3;
    r.arranger.record(nullptr, r.now); // from beat 8
    r.until(12.05);
    r.live.main = 3; // pad 2 on 12
    r.until(14.4);
    r.live.pads[0].controls.level10 = -50;
    r.until(14.45);
    r.live.pads[0].controls.level10 = -60; // the same eighth of a beat
    r.until(16.1);
    r.live.main = 2; // pad 1 off on 16
    r.until(20.3);   // a little after its third bar
    return r.arranger.recorded(nullptr, r.now);
}

void recorded()
{
    Rig r;
    const auto a = recordedOne(r);
    CHECK(a != nullptr);
    if (a == nullptr)
        return;
    CHECK(a->beats == 12 && a->takes.size() == 2 && a->events.size() == 5);
    const auto& e = a->events;
    CHECK(e[0].beat == 0 && e[0].pad == 0 && e[0].on && e[0].launch);   // the pads as they were, from its first beat
    CHECK(e[1].beat == 0 && e[1].pad == 1 && ! e[1].on && e[1].launch); // there from the start, off
    CHECK(e[2].beat == 4 && e[2].pad == 1 && e[2].on && e[2].launch);
    CHECK(e[3].beat == 6.375 && ! e[3].launch && e[3].controls.level10 == -60);
    CHECK(e[4].beat == 8 && e[4].pad == 0 && ! e[4].on && e[4].launch);
}

// A take that starts again while it is on MAIN is a change of its own, and is asked for as one
void restarted()
{
    Rig r;
    r.live.pads[0] = take(r.pool, 1);
    r.live.main = 1;
    r.live.launches[0] = 5;
    r.now = 8.3;
    r.arranger.record(nullptr, r.now);
    r.until(12.05);
    r.live.launches[0] = 6; // again on 12
    r.until(12.3);
    r.live.pads[0].controls.level10 = -50; // and a knob after it
    r.until(16.1);
    const auto a = r.arranger.recorded(nullptr, r.now);
    CHECK(a != nullptr);
    if (a == nullptr)
        return;
    CHECK(a->events.size() == 3 && ! a->events[0].restart);
    CHECK(a->events[1].beat == 4 && a->events[1].on && a->events[1].launch && a->events[1].restart);
    CHECK(! a->events[2].launch && ! a->events[2].restart);
    gui::home::ArrangerView v;
    app::fillLanes(v, *a);
    CHECK(v.lanes.size() == 1 && v.lanes[0].blocks.size() == 2);
    r.arranger.endRecording(0);
    r.arranger.play(r.now); // from 20
    std::uint32_t restarts = 0;
    for (const auto& d : r.play(*a, 30))
        restarts += d.restarts;
    CHECK(restarts == 1);
}

// Nothing on MAIN yet: the bar of the first take is the first one
void waited()
{
    Rig r;
    r.live.pads[0] = take(r.pool, 1);
    r.live.pads[1] = take(r.pool, 2);
    r.now = 9.3;
    r.arranger.record(nullptr, r.now);
    r.until(18.05);
    CHECK(r.arranger.recorded(nullptr, r.now) == nullptr);
    r.live.main = 1; // on beat 2 of a bar
    r.until(24.1);
    const auto a = r.arranger.recorded(nullptr, r.now);
    CHECK(a != nullptr);
    if (a != nullptr)
        CHECK(a->beats == 8 && a->events.size() == 2 && ! a->events[0].on && a->events[1].beat == 2 && a->events[1].on);
}

void playedBack()
{
    Rig r;
    const auto a = recordedOne(r);
    if (a == nullptr)
        return;
    r.arranger.endRecording(0);
    r.now = 21;
    r.arranger.play(r.now); // from 24
    CHECK(r.arranger.playing() && r.arranger.at(24) == 0);
    const auto d = r.play(*a, 40);
    CHECK(d.size() >= 4 && d.back().ended && ! r.arranger.playing());
    CHECK((d[0].launches & 3) != 0 && (d[0].main & 2) == 0);
    int knobs = 0;
    for (const auto& x : d)
        knobs += x.knobs != 0 ? 1 : 0;
    CHECK(knobs == 1);

    // A pad that is not ready keeps the change for later
    r.now = 41;
    r.arranger.play(r.now);
    CHECK(r.arranger.due(*a, 43.6, 0).launches == 0);
    CHECK((r.arranger.due(*a, 43.7, kAll).launches & 2) != 0);
}

void looped()
{
    Rig r;
    const auto one = recordedOne(r);
    if (one == nullptr)
        return;
    r.arranger.endRecording(0);
    app::Arrangement a = *one;
    a.loop = true;
    r.now = 21;
    r.arranger.play(r.now);
    int rounds = 0;
    for (const auto& d : r.play(a, 24 + 3 * 12 + 1))
        rounds += d.round ? 1 : 0;
    CHECK(rounds == 3 && r.arranger.playing());
    CHECK(r.arranger.at(r.now) >= 0.9 && r.arranger.at(r.now) < 1.1);
}

void overdubbed()
{
    Rig r;
    const auto base = recordedOne(r);
    if (base == nullptr)
        return;
    r.arranger.endRecording(0);
    r.live.main = 0;
    r.now = 21;
    r.arranger.play(r.now);
    // The pads follow the arrangement, then the DJ brings pad 3 in on its beat 6, to the end
    const auto follow = [&](double to)
    {
        for (; r.now < to; r.now += 0.01)
        {
            r.arranger.capture(r.now, r.live);
            const auto d = r.arranger.due(*base, r.now, kAll);
            for (std::size_t i = 0; i < 16; ++i)
                if (((d.launches | d.knobs) & (1u << i)) != 0)
                    r.live.pads[i] = d.to[i];
            r.live.main = (r.live.main & ~d.launches) | d.main;
        }
    };
    follow(26);
    r.arranger.record(base.get(), r.now);
    follow(30.05);
    r.live.main |= 4;
    follow(34);
    const auto over = r.arranger.recorded(base.get(), r.now);
    CHECK(over != nullptr && over->beats == base->beats && over->takes.size() == 3);
    if (over == nullptr)
        return;
    int third = 0;
    for (const auto& e : over->events)
        third += e.pad == 2 ? 1 : 0;
    CHECK(third == 2); // off at the start, on at its beat
    CHECK(std::any_of(over->events.begin(), over->events.end(),
                      [](const auto& e) { return e.pad == 2 && e.on && e.beat == 6; }));
}

// Recorded over round after round: what a round added plays from its own beat in the next, and stays there untouched
void overdubbedRounds()
{
    Rig r;
    const auto one = recordedOne(r);
    if (one == nullptr)
        return;
    r.arranger.endRecording(0);
    auto looping = *one;
    looping.loop = true;
    auto a = std::make_shared<const app::Arrangement>(looping);
    app::Arranger::Due asked;
    int rounds = 0;
    const auto go = [&](double to) // a launch falls on its beat, as the engine has it
    {
        for (; r.now < to; r.now += 0.01)
        {
            if (asked.launches != 0 && std::floor(r.now) > std::floor(r.now - 0.01))
            {
                for (std::size_t i = 0; i < 16; ++i)
                    if ((asked.launches & (1u << i)) != 0)
                        r.live.pads[i] = asked.to[i];
                r.live.main = (r.live.main & ~asked.launches) | asked.main;
                asked = {};
                r.live.settled = kAll;
            }
            r.arranger.capture(r.now, r.live);
            const auto d = r.arranger.due(*a, r.now, kAll);
            for (std::size_t i = 0; i < 16; ++i)
                if ((d.knobs & (1u << i)) != 0)
                    r.live.pads[i] = d.to[i];
            if (d.launches != 0)
            {
                asked = d;
                r.live.settled = kAll & ~d.launches;
            }
            if (d.round && r.arranger.recording())
            {
                ++rounds;
                if (auto next = r.arranger.recordedRound(*a); next != nullptr)
                    a = std::move(next);
                r.arranger.nextRound(*a, r.now, 0);
            }
        }
    };
    r.live.main = 0;
    r.now = 21;
    r.arranger.play(r.now); // from 24
    go(26);
    r.arranger.record(a.get(), r.now);
    go(30.05);
    r.live.main |= 4; // pad 3 on beat 6, to the end
    go(36.3);
    CHECK(rounds == 1 && a->events.size() == one->events.size() + 2);
    CHECK((r.live.main & 4) == 0); // off again until its beat
    const auto first = a->events;
    go(48.3);
    CHECK(rounds == 2 && a->events == first);
    go(54.5);
    CHECK((r.live.main & 4) != 0 && r.live.pads[0].controls.level10 == -60);
}

void shown()
{
    Rig r;
    const auto a = recordedOne(r);
    if (a == nullptr)
        return;
    gui::home::ArrangerView v;
    app::fillLanes(v, *a);
    CHECK(v.beats == 12 && v.lanes.size() == 2);
    CHECK(v.lanes[0].pad == 0 && v.lanes[0].blocks.size() == 1 && v.lanes[0].blocks[0].to == 8);
    CHECK(v.lanes[1].blocks.size() == 1 && v.lanes[1].blocks[0].from == 4 && v.lanes[1].blocks[0].to == 12);
    CHECK(v.span() == 12);
    // While it is recorded the lanes keep their width bar after bar, and what still plays ends where it is
    v.recording = true;
    const auto& ended = v.lanes[0].blocks[0];
    const auto& on = v.lanes[1].blocks[0];
    for (const double at : {8.5, 11.9, 12.2})
    {
        v.at = at;
        CHECK(v.span() == 32 && v.endOf(on) == at && v.endOf(ended) == 8);
    }
    v.at = 32;
    CHECK(v.span() == 64);
    v.loop = true; // over an arrangement that goes round: its length stays
    v.at = 2;
    CHECK(v.span() == 12 && v.endOf(on) == 12);
}

void held()
{
    app::AudioPool pool;
    app::History h(pool);
    app::Arrangement a;
    a.takes = {take(pool, 1)};
    a.beats = 4;
    a.events = {{0, 0, 0, true, {}, 0, true}};
    const auto asset = a.takes[0].asset;
    h.arrange(std::make_shared<const app::Arrangement>(a), 1);
    pool.release(asset, 1);
    const auto gone = [&]
    {
        engine::TakesSnapshot s;
        s.applied = 100;
        pool.collect(s);
        return pool.frames(asset) == nullptr;
    };
    CHECK(h.arrangement() != nullptr && h.arrangementHolds() && ! gone());
    h.arrange(nullptr, 2);
    CHECK(h.arrangement() == nullptr && ! gone()); // an undo brings it back
    CHECK(h.undo() != nullptr && h.arrangement() != nullptr);
    CHECK(h.redo() != nullptr && h.arrangement() == nullptr);
    h.clear(3);
    CHECK(gone());
}
} // namespace

int main()
{
    waited();
    recorded();
    restarted();
    playedBack();
    looped();
    overdubbed();
    overdubbedRounds();
    shown();
    held();
    if (failures == 0)
        std::printf("arranger: all passed\n");
    return failures == 0 ? 0 : 1;
}
