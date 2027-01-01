// SAMPLING's window on a deck's track (src/app/DirectWindow.h): which beats it holds, and how it moves.
#include "app/DirectWindow.h"

#include <cmath>
#include <cstdio>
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

bool near(double a, double b)
{
    return std::fabs(a - b) < 1e-6;
}

// 64 beats at 120 BPM, the first at 250 ms. The first bar starts on beat 3.
std::vector<prolink::GridBeat> track()
{
    std::vector<prolink::GridBeat> grid;
    for (std::uint32_t i = 0; i < 64; ++i)
        grid.push_back({250 + 500 * i, 12000, static_cast<std::uint8_t>((i + 2) % 4 + 1)});
    return grid;
}

void places()
{
    const auto grid = track();
    CHECK(near(app::beatAt(grid, 250), 1));
    CHECK(near(app::beatAt(grid, 1000), 2.5));
    CHECK(near(app::beatAt(grid, 0), 0.5));
    CHECK(near(app::beatAt(grid, 250 + 64 * 500), 65));
    for (const double beat : {-3.25, 0.5, 1.0, 7.75, 64.0, 70.5})
        CHECK(near(app::beatAt(grid, app::msAt(grid, beat)), beat));
    CHECK(near(app::barPhase(grid, 3), 0));
    CHECK(near(app::barPhase(grid, 4.5), 1.5));
    CHECK(near(app::barPhase(grid, 1), 2));
    CHECK(near(app::barPhase(grid, 0), 1));
    CHECK(near(app::barPhase(grid, 67), 0));
}

struct Page
{
    std::vector<prolink::GridBeat> grid = track();
    app::DirectWindow window;
    app::DirectWindow::Input in;
    Page()
    {
        in.track.id = 1;
        in.grid = grid;
        in.longestMs = 60000;
    }
    bool at(double now, int first, int beats)
    {
        in.now = now;
        window.follow(in);
        return window.on() && window.first() == first && window.beats() == beats;
    }
};

void follows()
{
    Page p;
    CHECK(p.at(3, 3, 4)); // counted from the first bar
    CHECK(p.at(6.9, 3, 4));
    CHECK(p.at(7, 7, 4));
    CHECK(p.at(1.5, 1, 4)); // before it: held inside the track
    CHECK(p.at(64.5, 61, 4));
    p.in.length = 16;
    CHECK(p.at(20, 19, 16));
    CHECK(! p.window.pinned());
    // The loop LENGTH learns, wherever it is
    p.in.length = p.in.loop = 8;
    p.in.loopFirst = 12;
    CHECK(p.at(13, 12, 8));
}

void moves()
{
    Page p;
    p.at(8, 7, 4);
    p.window.move(4);
    CHECK(p.window.pinned());
    CHECK(p.at(9, 11, 4));
    CHECK(near(p.window.centre(), 13));
    CHECK(p.at(30, 11, 4)); // it stays
    p.window.move(-100);
    CHECK(p.at(30, 1, 4));
    p.window.move(100);
    CHECK(p.at(30, 61, 4));
    p.window.release();
    CHECK(p.at(30, 29, 4)); // and the ones after it are counted from there
    // A step under the length shifts the phrases too
    p.window.move(1);
    p.window.release();
    CHECK(p.at(30.5, 30, 4));
    CHECK(near(p.window.centre(), 30.5));
}

void jumps()
{
    Page p;
    p.at(8, 7, 4);
    CHECK(p.window.fromBarOne() == 4);
    p.window.jump(1, 32);
    CHECK(p.window.pinned() && p.at(8, 39, 4) && p.window.fromBarOne() == 36);
    p.window.jump(1, 32); // it would leave the track
    CHECK(p.at(8, 39, 4));
    p.window.jump(-3, 32); // as far as whole ones go
    CHECK(p.at(8, 7, 4));
    p.window.release();
    p.at(8, 7, 4);
    p.window.jump(-1, 32); // nowhere to go: it still follows the deck
    CHECK(! p.window.pinned());
}

void picks()
{
    Page p;
    p.at(8, 7, 4);
    p.window.pick(20);
    CHECK(p.window.pinned());
    CHECK(p.at(8, 19, 4));
    p.window.pick(8.5); // the one that plays
    CHECK(! p.window.pinned());
    CHECK(p.at(11, 11, 4));
    p.window.pick(500);
    CHECK(p.at(11, 61, 4));
}

void ends()
{
    Page p;
    p.at(8, 7, 4);
    p.window.move(4);
    p.in.track.id = 2; // another track
    CHECK(p.at(8, 7, 4));
    p.window.move(4);
    p.in.grid = {}; // not read for a moment
    p.at(8, 0, 0);
    CHECK(! p.window.on() && ! p.window.pinned());
    p.in.grid = p.grid;
    CHECK(p.at(8, 11, 4));
    p.window.close();
    CHECK(! p.window.on());
    CHECK(p.at(8, 7, 4));
    // Longer than a take can be, or a damaged grid
    p.in.longestMs = 1000;
    p.at(8, 0, 0);
    CHECK(! p.window.on());
    p.in.longestMs = 60000;
    p.grid[40].bpm100 = 0;
    p.at(8, 0, 0);
    CHECK(! p.window.on());
}

// A track that no deck plays: the window starts on its first bar, stays where it is moved, and PHONES go round it
void still()
{
    Page p;
    p.in.still = true;
    p.at(40, 3, 4);
    CHECK(p.window.pinned());
    p.window.move(8);
    CHECK(p.at(40, 11, 4) && p.window.pinned());
    p.window.release();
    CHECK(p.at(40, 11, 4) && p.window.pinned());
    p.window.close(); // INPUT was elsewhere meanwhile
    CHECK(p.at(40, 11, 4) && p.window.pinned());

    // Alone, at the track's own tempo of 120
    app::WindowRound r;
    auto a = r.at(p.grid, 11, 4, {}, 1000);
    CHECK(near(a.beat, 11) && near(a.speed, 1));
    a = r.at(p.grid, 11, 4, {}, 2250);
    CHECK(near(a.beat, 13.5));
    a = r.at(p.grid, 11, 4, {}, 3250);
    CHECK(near(a.beat, 11.5));
    // On a clock of 126: bar on bar, and faster
    a = r.at(p.grid, 11, 4, {true, 2.25, 126, false}, 3260);
    CHECK(near(a.beat, 13.25) && near(a.speed, 1.05));
    // Moved by a beat, the bars stay on the clock's
    a = r.at(p.grid, 12, 4, {true, 0, 126, false}, 3270);
    CHECK(near(a.beat, 15));
    // The whole of a longer window is played
    r.stop();
    double last = 0;
    for (int i = 0; i <= 28; ++i)
        last = r.at(p.grid, 11, 16, {true, std::fmod(i * 0.5, 4), 120, false}, 1000 + i * 250).beat;
    CHECK(near(last, 25));
    // A clock at half the track's tempo, taken twice
    r.stop();
    a = r.at(p.grid, 11, 4, {true, 1, 61, true}, 0);
    CHECK(near(a.beat, 13) && near(a.speed, 122.0 / 120));
    a = r.at(p.grid, 11, 4, {true, 1, 61, false}, 0);
    CHECK(near(a.speed, 61.0 / 120));
}

// The loop a deck goes round, for PHONES to go round it too
void loops()
{
    const auto grid = track();
    const auto loop = app::loopSpan(grid, 11, 2, 12, 60000);
    CHECK(loop && near(loop->fromMs, 5250) && near(loop->toMs, 6250));
    CHECK(near(loop->at(5250), 5250) && near(loop->at(6249), 6249));
    CHECK(near(loop->at(6250), 5250) && near(loop->at(6400), 5400)); // its next beat is not here yet
    CHECK(near(loop->at(5200), 6200));
    CHECK(! app::loopSpan(grid, 11, 2, 13, 60000) && ! app::loopSpan(grid, 11, 2, 10, 60000)); // it is not in it
    CHECK(! app::loopSpan(grid, 0, 2, 12, 60000) && ! app::loopSpan(grid, 11, 0, 11, 60000));
    CHECK(! app::loopSpan(grid, 11, 8, 12, 3000) && ! app::loopSpan({}, 11, 2, 12, 60000));
}
} // namespace

int main()
{
    loops();
    places();
    follows();
    moves();
    jumps();
    picks();
    ends();
    still();
    std::printf(failures == 0 ? "direct_window_test: ok\n" : "direct_window_test: %d failed\n", failures);
    return failures == 0 ? 0 : 1;
}
