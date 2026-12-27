// The timeline as the home screen draws it: a column of a waveform is a pixel, each one drawn at its own place.
#include "app/Timeline.h"
#include "gui/screens/home/HomeLayout.h"
#include "gui/screens/home/HomeScreen.h"

#include <cstdio>
#include <memory>

namespace
{
int failures = 0;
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
        in.widthPx = gui::home::timelineWidth(frame);
        in.frame = frame;
        in.backBars = back;
        in.aheadBars = ahead;
        app::fillTimeline(t, in);
        t.laneCount = 0;
    };
    const auto past = [](TimelineView& v) -> auto& { return v.past; };
    const auto output = [](TimelineView& v) -> auto& { return v.output; };
    const auto track = [](TimelineView& v) -> auto& { return v.lanes[0].wave; };

    fill(Layout::Sequence);
    for (const bool sampling : {false, true})
    {
        view->sampling = sampling;
        const Box a = gui::home::kTimelineBox;
        const auto boxes =
            gui::home::signalBoxes({a.x, a.y, a.w, std::round(a.h * gui::home::inputLaneShare(sampling))}, sampling);
        eachAtItsPixel("LINE IN in layout A", *view, boxes.input, t.nowPx, past);
        if (! sampling)
            eachAtItsPixel("MAIN in layout A", *view, boxes.main, t.nowPx, output);
    }
    view->sampling = false;
    fill(Layout::Pads);
    eachAtItsPixel("MAIN in layout C", *view, gui::home::signalBoxes(gui::home::kBarStripBox, false).main, t.nowPx,
                   output);
    fill(Layout::Capture);
    eachAtItsPixel("the output in layout B", *view, gui::home::outputLaneBox(), t.nowPx, output);
    t.laneCount = 1;
    t.lanes[0].hasWave = true;
    eachAtItsPixel("a deck in layout B", *view, gui::home::laneBox(0, 1), t.widthPx, track);
    t.lanes[0].input = true;
    eachAtItsPixel("the input deck in layout B", *view, gui::home::laneBox(0, 1), t.widthPx, track);
    view->sampling = true;
    eachAtItsPixel("LINE IN in layout B", *view, gui::home::laneBox(0, 1), t.nowPx, past);
}
} // namespace

int main()
{
    waveforms(4, 4);
    waveforms(1, 4);
    waveforms(4, 1);
    if (failures == 0)
        std::printf("lanes draw: all passed\n");
    return failures == 0 ? 0 : 1;
}
