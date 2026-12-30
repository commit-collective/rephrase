// View D's pads and knobs (app/LoopPads.h) and its waveform (app/RoundWave.h).
#include "app/LoopPads.h"

#include "app/RoundWave.h"
#include "gui/screens/home/HomeView.h"

#include <cstdio>
#include <optional>

namespace
{
int failures = 0;
#define CHECK(x)                                                                                                       \
    do                                                                                                                 \
        if (! (x))                                                                                                     \
        {                                                                                                              \
            std::printf("FAILED %s:%d: %s\n", __FILE__, __LINE__, #x);                                                 \
            ++failures;                                                                                                \
        }                                                                                                              \
    while (false)

using Spec = engine::LoopSpec;
constexpr int kBeat = engine::kLoopUnitsPerBeat;
constexpr Spec beats(int from, int to) // pads, both in it
{
    return {(to - from + 1) * kBeat, from * kBeat};
}

void order()
{
    constexpr int kBeats[16] = {12, 13, 14, 15, 8, 9, 10, 11, 4, 5, 6, 7, 0, 1, 2, 3}; // from the bottom left pad
    for (int pad = 0; pad < 16; ++pad)
        CHECK(app::loopBeatOf(pad) == kBeats[pad] && app::loopBeatOf(kBeats[pad]) == pad);
}

// A pad pressed and let go
std::optional<Spec> tap(app::LoopPads& pads, int pad, const Spec& now)
{
    const auto pressed = pads.press(pad, now);
    const auto let = pads.release(pad, now);
    CHECK(! pressed || ! let); // one change at most
    return pressed ? pressed : let;
}

void inAndOut()
{
    app::LoopPads pads;
    CHECK(! tap(pads, 4, {}) && pads.in() == 4);
    CHECK(tap(pads, 7, {}) == beats(4, 7) && pads.in() == -1);
    CHECK(! tap(pads, 9, {}));
    CHECK(tap(pads, 2, {}) == beats(2, 9)); // the other way round
    CHECK(! tap(pads, 15, {}));
    CHECK(tap(pads, 15, {}) == beats(15, 15)); // twice the same: its beat
    CHECK(! tap(pads, 3, {}));
    pads.cancel();
    CHECK(! tap(pads, 6, {}) && pads.in() == 6);
    CHECK(tap(pads, 9, beats(2, 5)) == beats(2, 9) && pads.in() == -1); // a loop came on meanwhile
    CHECK(! pads.press(-1, {}) && ! pads.press(16, {}) && pads.in() == -1);
}

void ends()
{
    app::LoopPads pads;
    const Spec loop = beats(4, 11);
    CHECK(tap(pads, 2, loop) == beats(2, 11));
    CHECK(tap(pads, 6, loop) == beats(6, 11));
    CHECK(tap(pads, 9, loop) == beats(4, 9));
    CHECK(tap(pads, 14, loop) == beats(4, 14));
    CHECK(! tap(pads, 4, loop) && ! tap(pads, 11, loop)); // where they are
    CHECK(tap(pads, 6, beats(4, 8)) == beats(4, 6));      // as near to both: the OUT
    CHECK(tap(pads, 2, beats(4, 4)) == beats(2, 4));      // one beat grows both ways
    CHECK(tap(pads, 6, beats(4, 4)) == beats(4, 6));
    CHECK(tap(pads, 3, {1, 3 * kBeat}) == beats(3, 3)); // a roll becomes its beat
    CHECK(tap(pads, 5, {1, 3 * kBeat}) == beats(3, 5));
}

void twoPads()
{
    app::LoopPads pads;
    const Spec loop = beats(0, 3);
    CHECK(! pads.press(12, loop) && pads.held() == 12); // nothing is heard until it is let go
    CHECK(pads.press(15, loop) == beats(12, 15) && pads.held() == -1);
    CHECK(pads.press(13, beats(12, 15)) == beats(12, 13)); // the first is still held
    CHECK(! pads.release(13, beats(12, 13)) && ! pads.release(12, beats(12, 13)));
    CHECK(! pads.press(1, loop));
    CHECK(pads.press(0, loop) == beats(0, 1)); // the other way round
    CHECK(! pads.release(1, beats(0, 1)) && ! pads.release(0, beats(0, 1)));
    CHECK(! pads.press(5, {}) && pads.in() == 5); // with no loop too
    CHECK(pads.press(8, {}) == beats(5, 8) && pads.in() == -1);
    CHECK(! pads.release(8, beats(5, 8)) && ! pads.release(5, beats(5, 8)));

    CHECK(! pads.press(9, loop));
    CHECK(! pads.release(9, {}) && pads.held() == -1); // the loop was let go meanwhile
    CHECK(! pads.press(9, loop));
    pads.letGo(); // its release never comes
    CHECK(! pads.press(6, loop) && pads.release(6, loop) == beats(0, 6));
    CHECK(! pads.press(9, loop));
    pads.cancel();
    CHECK(! pads.release(9, loop));
}

void knobs()
{
    CHECK(app::loopLonger(beats(4, 7), 1) == beats(4, 11));
    CHECK(app::loopLonger(beats(4, 7), -2) == beats(4, 4));
    CHECK(app::loopLonger(beats(4, 6), 1) == beats(4, 7)); // three beats: four, or two
    CHECK(app::loopLonger(beats(4, 6), -1) == beats(4, 5));
    CHECK(app::loopLonger(beats(14, 15), 1) == beats(12, 15));
    CHECK(app::loopLonger(beats(4, 7), 99) == beats(0, 15));
    CHECK(app::loopLonger(beats(4, 7), -99) == Spec(1, 32));
    CHECK(app::loopMoved(beats(4, 7), 1) == beats(5, 8));
    CHECK(app::loopMoved(beats(4, 7), -9) == beats(0, 3));
    CHECK(app::loopMoved(beats(4, 7), 99) == beats(12, 15));
    CHECK(app::loopMoved({2, 32}, 1) == Spec(2, 40)); // a roll too, always from a beat
    CHECK(app::loopMoved({2, 32}, 99) == Spec(2, 120));
    for (int length : {1, 2, 4, 8, 24, 32, 128})
        for (int clicks = -9; clicks <= 9; ++clicks)
        {
            CHECK(app::loopLonger({length, 0}, clicks).valid());
            CHECK(app::loopMoved({length, 0}, clicks).valid());
        }
}

void waveform()
{
    constexpr int kPerBeat = gui::home::kLoopWave / engine::kLoopRoundBeats;
    app::RoundWave<gui::home::kLoopWave> wave;
    const auto at = [&](double beat) { return wave.bins()[static_cast<std::size_t>(beat * kPerBeat)]; };
    const auto loud = [](float peak) { return base::WaveColumn{base::WaveColumn::scaled(peak), 10, 20, 30}; };
    const auto run = [&](double from, double to, float peak, bool hold = false)
    {
        for (int k = static_cast<int>(from * 48) + 1; k <= static_cast<int>(to * 48); ++k)
        {
            wave.push(loud(peak));
            wave.place(static_cast<float>(std::fmod(k / 48.0, 16.0)), 16, hold);
        }
    };
    run(0, 16, 0.5f);
    for (const auto& bin : wave.bins()) // no gaps
        CHECK(bin == loud(0.5f));
    run(16, 20, 0.2f); // the next round, over the one before
    CHECK(at(1) == loud(0.2f) && at(3.5) == loud(0.2f) && at(4.5) == loud(0.5f) && at(15.5) == loud(0.5f));
    run(20, 26, 0.9f, true); // a loop is heard: the picture stays
    CHECK(at(3.5) == loud(0.2f) && at(5) == loud(0.5f));
    run(26, 27, 0.7f);
    CHECK(at(9.5) == loud(0.5f) && at(10.5) == loud(0.7f));
    wave.push(loud(1));
    wave.place(2, 16, false); // it jumped
    CHECK(at(1.9) == loud(0.2f) && at(11.5) == loud(0.5f));

    wave.clear(1); // a round of 4 beats, with more bins than columns
    CHECK(wave.bins()[0] == base::WaveColumn{});
    for (int k = 1; k <= 4 * 48; ++k)
    {
        wave.push(loud(0.5f));
        wave.place(static_cast<float>(std::fmod(1 + k / 48.0, 4.0)), 4, false);
    }
    for (const auto& bin : wave.bins())
        CHECK(bin == loud(0.5f));
}

void looks()
{
    using View = gui::home::LoopView;
    using Look = View::Look;
    View v;
    CHECK(v.look(0) == Look::Off);
    v.cells.fill(View::Cell::Ready);
    v.heard = true;
    v.beat = 13.4f;
    v.cells[4] = View::Cell::In;
    CHECK(v.look(13) == Look::Main && v.look(4) == Look::Waits && v.look(5) == Look::Ready);

    v.cells[4] = v.cells[5] = View::Cell::Loop;
    v.on = v.waits = true;
    CHECK(v.look(13) == Look::Main && v.look(4) == Look::Waits && v.look(5) == Look::Waits);
    v.waits = false;
    v.loopBeat = 5.4f;
    CHECK(v.look(13) == Look::Main && v.look(4) == Look::Loop && v.look(5) == Look::Heard);

    v.beat = 5.4f; // both on one pad: white, then orange
    CHECK(v.look(5) == Look::Main);
    v.beat = v.loopBeat = 5.6f;
    CHECK(v.look(5) == Look::Heard);
}
} // namespace

int main()
{
    looks();
    order();
    inAndOut();
    ends();
    twoPads();
    knobs();
    waveform();
    if (failures == 0)
        std::puts("loop_pads_test ok");
    return failures == 0 ? 0 : 1;
}
