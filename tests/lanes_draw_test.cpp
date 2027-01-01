// The timeline as the home screen draws it: a column of a waveform is a pixel, each one drawn at its own place.
#include "app/Timeline.h"
#include "gui/screens/home/CapturePage.h"
#include "gui/screens/home/HomeLayout.h"
#include "gui/screens/home/HomeScreen.h"

#include <cstdio>
#include <memory>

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
using gui::home::Box;
using gui::home::Frame, gui::home::Layout;
using gui::home::TimelineView;

// Where the tallest column of a waveform is drawn in `box`, from its left edge, -1 without one
int tallestAt(const gui::DrawList& dl, const Box& box)
{
    int at = -1;
    std::uint8_t tallest = 0;
    for (const auto& c : dl.commands())
    {
        const auto& r = c.rect;
        const bool inside = r.x >= box.x && r.right() <= box.x + box.w && r.y >= box.y && r.bottom() <= box.y + box.h;
        if (c.op != gui::DrawCmd::Op::Wave || ! inside)
            continue;
        const auto bars = dl.barsOf(c);
        for (std::size_t i = 0; i < bars.size(); ++i)
            if (bars[i].tall[0] > tallest)
            {
                tallest = bars[i].tall[0];
                at = static_cast<int>(r.x - box.x) + static_cast<int>(i);
            }
    }
    return at;
}

// One loud column at a time, from the first to the last
template <typename Wave>
void eachAtItsPixel(const char* name, gui::home::HomeView& view, const Box& box, int count, Wave wave)
{
    gui::FocusState focus;
    const gui::TextMeasure measure = [](gui::TextStyleId, std::string_view text)
    { return static_cast<float>(text.size()) * 6; };
    const gui::UiContext ctx{gui::theme::palette(), measure, 0, focus};
    gui::DrawList dl;
    int wrong = 0;
    for (int px = 0; px < count; ++px)
    {
        auto& column = wave(view.timeline)[static_cast<std::size_t>(px)];
        column = {255, 0, 0, 0};
        dl.clear();
        gui::home::HomeScreen{}.build(dl, view, ctx);
        wrong += tallestAt(dl, box) != px;
        column = {};
    }
    if (count > 0 && wrong == 0)
        return;
    std::printf("FAIL %s: %d of %d columns are not at their pixel\n", name, wrong, count);
    ++failures;
}

void waveforms(int back, int ahead)
{
    const auto view = std::make_unique<gui::home::HomeView>();
    auto& t = view->timeline;
    const auto fill = [&](Layout layout)
    {
        view->layout = layout;
        const Frame frame = gui::home::frameOf(*view);
        app::TimelineInput in;
        in.nowMs = 10000;
        in.widthPx = gui::home::kTimelineWidth;
        in.frame = frame;
        in.backBars = back;
        in.aheadBars = ahead;
        app::fillTimeline(t, in);
        t.laneCount = 0;
    };
    const auto past = [](TimelineView& v) -> auto& { return v.past; };
    const auto output = [](TimelineView& v) -> auto& { return v.output; };
    const auto track = [](TimelineView& v) -> auto& { return v.lanes[0].wave; };

    fill(Layout::Grid);
    eachAtItsPixel("the output in layout C", *view, gui::home::gridBoxes(t, false).main, t.nowPx, output);
    t.laneCount = 1;
    t.lanes[0].hasWave = t.lanes[0].live = t.lanes[0].playing = true;
    const auto lane = gui::home::gridBoxes(t, false).lanes[0];
    eachAtItsPixel("a deck in layout C", *view, lane, t.widthPx, track);
    t.lanes[0].input = true;
    eachAtItsPixel("the input deck in layout C", *view, lane, t.widthPx, track);
    view->link.lineIn = true;
    eachAtItsPixel("LINE IN in layout C", *view, gui::home::gridBoxes(t, true).lineIn, t.nowPx, past);
}

// SAMPLING: the names over the bars stay on the waveform and apart, and only the one a pad does not take is touched
void names()
{
    using View = gui::home::CaptureView;
    const auto view = std::make_unique<gui::home::HomeView>();
    auto& t = view->timeline;
    t.backBeats = t.aheadBeats = 24;
    t.widthPx = static_cast<int>(gui::home::kCaptureWave.w);
    t.nowPx = t.widthPx / 2;
    auto& v = view->capture;
    const auto wave = gui::home::kCaptureWave;
    for (const float beats : {1.0f, 2.0f, 4.0f, 8.0f, 16.0f, 32.0f})
        for (const float ahead : {0.0f, 3.0f, 15.0f})
        {
            v.kept = {View::Mark::Coming, ahead, ahead + beats};
            v.other = {View::Mark::Chosen, -beats, 0};
            const auto next = captureTagBox(*view, v.kept), last = captureTagBox(*view, v.other);
            CHECK(last.x >= wave.x && last.x + last.w <= next.x && next.x + next.w <= wave.x + wave.w);
            CHECK(otherTagAt(*view, static_cast<int>(last.x) + 2, static_cast<int>(last.y) + 30));
            CHECK(! otherTagAt(*view, static_cast<int>(next.x) + 2, static_cast<int>(next.y) + 5));
            CHECK(! otherTagAt(*view, static_cast<int>(last.x) + 2, static_cast<int>(wave.y + wave.h) - 5));
        }
    v.other = {};
    CHECK(! otherTagAt(*view, static_cast<int>(wave.x) + 2, static_cast<int>(wave.y) + 2));
}

// SAMPLING, a deck in a loop: what a pad takes is in the loop, wherever the bars would be if it went on
void inLoop()
{
    using View = gui::home::CaptureView;
    View v;
    v.loopFrom = -3;
    v.loopTo = 1; // a loop of 4, on its last beat
    const auto is = [&](float from, float to, float wantFrom, float wantTo)
    {
        const auto b = v.inLoop({View::Mark::Coming, from, to});
        return std::fabs(b.from - wantFrom) < 0.001f && std::fabs(b.to - wantTo) < 0.001f;
    };
    CHECK(is(1, 5, -3, 1));         // the next 4
    CHECK(is(-7, -3, -3, 1));       // the last 4
    CHECK(is(0.98f, 4.98f, -3, 1)); // a boundary a hair before the loop's end
    CHECK(is(1, 9, -3, 1));         // more than the loop
    CHECK(is(5, 7, -3, -1));        // less than it
    CHECK(is(4, 6, 0, 2));          // across its end, which goes on from its start
    CHECK(! v.inLoop(View::Bars{}).shown());
    v.loopTo = v.loopFrom;
    CHECK(is(1, 5, 1, 5)); // no loop
}
} // namespace

int main()
{
    names();
    inLoop();
    waveforms(4, 4);
    waveforms(1, 4);
    waveforms(4, 1);
    if (failures == 0)
        std::printf("lanes draw: all passed\n");
    return failures == 0 ? 0 : 1;
}
