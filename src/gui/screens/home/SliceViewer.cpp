#include "gui/screens/home/SliceViewer.h"

#include "base/SliceCut.h"
#include "gui/screens/home/GrooveView.h"
#include "gui/screens/home/LoopView.h"
#include "gui/screens/home/StemsView.h"
#include "gui/screens/home/TakeShares.h"
#include "gui/screens/home/WaveDraw.h"
#include "gui/screens/home/WholeTake.h"
#include "gui/theme/Theme.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <string>

namespace gui::home
{
namespace
{
constexpr float kWholeH = 36, kWholeGap = 8; // the whole take, over its loop

// HOT SLICE shows its steps, SLICE its markers
bool steps(const HomeView& view)
{
    return view.page == HomePage::Groove;
}
float lineBeats(const HomeView& view, const TakeCell& c)
{
    return steps(view) ? c.stepBeats : c.markerBeats;
}
int linesIn(const TakeCell& c, float size)
{
    return std::max(static_cast<int>(std::ceil(c.roundBeats / size - 0.001f)), 1);
}

// The selected take when it plays, else nullptr
const TakeCell* shownTake(const HomeView& view)
{
    const int sel = view.takes.selected;
    if (sel < 0 || sel >= static_cast<int>(view.takes.cells.size()))
        return nullptr;
    const TakeCell& c = view.takes.cells[static_cast<std::size_t>(sel)];
    return c.state == TakeCell::State::Playing && c.roundBeats > 0 && c.markerBeats > 0 && c.stepBeats > 0 ? &c
                                                                                                           : nullptr;
}
base::SliceGrid<float> gridOf(const TakeCell& c)
{
    return {c.sliced ? c.markerBeats : c.stepBeats, c.stepBeats, c.roundBeats, 0.001f};
}
} // namespace

std::string slicesText(const HomeView& view)
{
    const TakeCell* c = shownTake(view);
    if (c == nullptr)
        return {};
    const int count = linesIn(*c, lineBeats(view, *c));
    if (steps(view))
        return std::to_string(count) + (count == 1 ? " STEP" : " STEPS");
    return std::to_string(count) + (count == 1 ? " SLICE" : " SLICES") + (c->sliced ? "" : " \xC2\xB7 OFF ON REPITCH");
}

void sliceViewer(DrawList& dl, const HomeView& view, const UiContext& ctx, const RectF& r)
{
    const auto& p = ctx.palette;
    const auto faded = [](std::uint32_t c, float a) { return ::gui::theme::withOpacity(c, a); };
    const float over = kWholeH + kWholeGap;
    const RectF box{r.x, r.y + over, r.w, r.h - over};
    dl.stroke(box, p.line, static_cast<float>(::gui::tokens::borderHairline));

    const TakeCell* c = shownTake(view);
    if (c == nullptr)
    {
        dl.text(box.x + box.w * 0.5f, box.y + box.h * 0.5f, Align::Centre, TextStyleId::Label, p.muted,
                view.track ? "A PAD SELECTS A PLAYING TAKE" : "HOLD MUTE + PAD: SELECT A TAKE");
        return;
    }

    const RectF whole{r.x, r.y, r.w, kWholeH};
    wholeTake(dl, ctx, *c, view.audible(), whole, view.waveStyle, lineBeats(view, *c), takeHeadInk(view, p),
              view.partHeard ? std::span<const base::WaveColumn>(view.sliceWave) : std::span<const base::WaveColumn>{});
    dl.stroke(whole, p.line, static_cast<float>(::gui::tokens::borderHairline));

    // What it plays, cut as the engine cuts it. On REPITCH only the variations do. With none on, where they would cut
    // shows dim.
    const auto& g = view.groove;
    const bool grooves = g.on(), cut = c->sliced || grooves;
    const auto grid = gridOf(*c);
    const auto stepOf = [&](int number)
    {
        GrooveView::Slice step;
        step.from = static_cast<std::uint8_t>(number);
        return grooves && number < GrooveView::kMaxSlices ? g.slices[static_cast<std::size_t>(number)] : step;
    };
    const auto cutAt = [&](float beat)
    {
        const int number = grid.stepAt(beat);
        const auto s = stepOf(number);
        return grid.cut(beat, number, {s.from, s.parts, s.back, s.row >= 0});
    };

    const float perBeat = box.w / c->roundBeats;
    const auto edge = [&](float beat) { return box.x + std::min(beat * perBeat, box.w); };
    const float size = lineBeats(view, *c);
    const int slices = linesIn(*c, size);
    const std::uint32_t colour = c->onMain ? p.on : p.text;

    // A gap that LOOP or PING-PONG fills is amber, as the mark at SLICE GAP: what fills it can be too quiet to see
    if (fillsGaps(*c))
        for (float beat = 0; beat < c->roundBeats - grid.close;)
        {
            const auto slice = cutAt(beat);
            const float gap = slice.start + slice.length * c->speed, end = slice.start + slice.until;
            if (const float from = std::max(gap, beat); from < end && ! stepOf(grid.stepAt(beat)).silent)
                dl.fill({edge(from), box.y, edge(end) - edge(from), box.h}, faded(p.warn, 0.28f));
            beat = std::max(end, beat + grid.close);
        }

    // What the groove changes, in its row's colour: a band on top, and the step's background
    if (grooves)
        for (int i = 0; i < std::min(grid.steps(), GrooveView::kMaxSlices); ++i)
            if (const auto& s = g.slices[static_cast<std::size_t>(i)]; s.row >= 0)
            {
                constexpr float kBand = 4;
                const std::uint32_t row = 0xFF000000u | kGrooveLook[static_cast<std::size_t>(int{s.row})].rgb;
                const float x = edge(grid.stepTop(i)), w = edge(grid.stepEnd(i)) - x;
                dl.fill({x, box.y, w, kBand}, row);
                dl.fill({x, box.y + kBand, w, box.h - kBand}, faded(row, 0.32f));
            }

    const float middle = box.y + box.h * 0.5f, reach = box.h * 0.5f - 4;
    // On SLICE, the round as it sounds: each slice at the take's own speed, its gap filled and fainter
    const float column = roundShare(*c) / box.w / (c->sliced && c->speed > 0 ? c->speed : 1.0f);
    // Worked out once for the two waveforms that can be drawn
    struct Spot
    {
        float from = 0; // the part of the take heard there
        bool silent = false, filled = false;
    };
    std::array<Spot, static_cast<std::size_t>(kScreenRight - kScreenLeft)> spots;
    const auto wide = std::min(static_cast<std::size_t>(std::ceil(box.w)), spots.size());
    for (std::size_t i = 0; i < wide; ++i)
    {
        float beat = static_cast<float>(i) / perBeat;
        SliceSound sound;
        if (cut)
        {
            const auto slice = cutAt(beat);
            const auto step = stepOf(grid.stepAt(beat));
            const float speed = c->sliced ? c->speed : 1;
            sound = sliceSound(std::max(beat - slice.start, 0.0f), slice.length, speed, c->sliceGap);
            if (step.back && speed > 0)
                sound.at = std::max(std::min(slice.length, slice.length / speed) - sound.at, 0.0f);
            sound.silent = sound.silent || step.silent;
            beat = std::min(slice.top + sound.at, c->roundBeats);
        }
        spots[i] = {playedShare(*c, beat / c->roundBeats), sound.silent, sound.filled};
    }
    const auto draw = [&](std::span<const base::WaveColumn> columns, const WaveLook& look, float alpha)
    {
        dl.wave(box.x, middle, reach, WaveSide::Both);
        for (const auto& spot : std::span(spots).first(wide))
        {
            const float bright = spot.filled ? 0.5f * alpha : alpha;
            if (spot.silent)
                waveColumn(dl, {}, look, bright);
            else
                takeColumn(dl, columns, spot.from, spot.from + column, look, bright);
        }
    };
    if (view.partHeard) // the whole take behind the stems that are heard
        draw(view.sliceWave, {WaveStyle::Solid, p.text}, kWaveBehind);
    draw(view.audible(), {view.waveStyle, colour}, 1);

    const bool shown = steps(view) ? cut : c->sliced;
    for (int i = 0; i < slices; ++i)
    {
        const float beat = static_cast<float>(i) * size;
        markerLine(dl, ctx, edge(beat), box.y, box.h, beat, shown ? 1 : 0.4f);
    }
    heardStemLabels(dl, view, ctx, box.x + box.w - 4, box.y + 8);
    if (showsPlace(*c))
        playheadIn(dl, box, c->progress, takeHeadInk(view, p));
}
} // namespace gui::home
