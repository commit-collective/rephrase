#include "gui/screens/home/SliceViewer.h"

#include "base/SliceCut.h"
#include "gui/screens/home/GrooveView.h"
#include "gui/screens/home/TakeShares.h"
#include "gui/screens/home/WaveDraw.h"
#include "gui/theme/Theme.h"

#include <algorithm>
#include <cmath>
#include <string>

namespace gui::home
{
namespace
{
constexpr float kWholeH = 36, kWholeGap = 8; // the whole take, over its loop
constexpr float kGridMin = 7;                // the least room between two lines of the whole take's grid

// A marker's line in either waveform: the ones on a beat stand out
void markerLine(DrawList& dl, const UiContext& ctx, float x, float y, float h, float beats, float opacity)
{
    const bool onBeat = std::fabs(beats - std::round(beats)) < 0.01f;
    dl.fill({std::round(x), y, 1, h}, ::gui::theme::withOpacity(ctx.palette.text, (onBeat ? 0.6f : 0.3f) * opacity));
}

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

// The whole take, with the part START and LENGTH loop lit in it, and where it plays. The loop is drawn as POSITION
// moves it, so it lines up with the waveform below.
void wholeTake(DrawList& dl, const HomeView& view, const UiContext& ctx, const TakeCell& c, const RectF& r)
{
    const auto& p = ctx.palette;
    const std::uint32_t colour = c.onMain ? p.on : p.text;
    const float share = roundShare(c), start = wrapShare(c.roundStart), middle = r.y + r.h * 0.5f;
    const auto shade = [&](float from, float to)
    { dl.fill({r.x + from * r.w, r.y, (to - from) * r.w, r.h}, ::gui::theme::withOpacity(colour, 0.16f)); };
    shade(share >= 1 ? 0 : start, std::min(share >= 1 ? 1 : start + share, 1.0f));
    if (share < 1 && start + share > 1) // over the take's end
        shade(0, start + share - 1);
    dl.wave(r.x, middle, r.h * 0.5f - 2, WaveSide::Both);
    for (int i = 0; static_cast<float>(i) < r.w; ++i)
    {
        const float at = (static_cast<float>(i) + 0.5f) / r.w;
        const float into = wrapShare(at - start);
        const bool in = share >= 1 || into < share;
        const float from = in ? playedShare(c, into / share) : at;
        const auto part = takePart(view.sliceWave, from, from + 1 / r.w);
        waveColumn(dl, part, {view.waveStyle, colour}, in ? 1 : 0.3f);
    }
    // The slices' markers or the steps, from the loop's start. A long take shows every second one, or fewer.
    const float beats = static_cast<float>(c.beats);
    float step = lineBeats(view, c);
    while (step < beats && step * r.w / beats < kGridMin)
        step *= 2;
    for (int i = 0; static_cast<float>(i) * step < beats - 0.001f; ++i)
    {
        const float beat = static_cast<float>(i) * step;
        markerLine(dl, ctx, r.x + wrapShare(start + beat / beats) * r.w, r.y, r.h, beat, 0.6f);
    }
    dl.stroke(r, p.line, static_cast<float>(::gui::tokens::borderHairline));
    const auto mark = [&](float at)
    { dl.fill({std::min(std::round(r.x + at * r.w), r.x + r.w - 2), r.y, 2, r.h}, p.text); };
    if (share < 1)
    {
        const float end = start + share;
        mark(start);
        mark(end > 1.001f ? end - 1 : end);
    }
    if (showsPlace(c))
        mark(wrapShare(start + std::clamp(c.progress, 0.0f, 1.0f) * share));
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

    wholeTake(dl, view, ctx, *c, {r.x, r.y, r.w, kWholeH});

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

    const float perBeat = box.w / c->roundBeats, progress = std::clamp(c->progress, 0.0f, 1.0f);
    const auto edge = [&](float beat) { return box.x + std::min(beat * perBeat, box.w); };
    const float size = lineBeats(view, *c), place = progress * c->roundBeats;
    const int slices = linesIn(*c, size), now = std::min(static_cast<int>(place / size), slices - 1);
    const float nowFrom = edge(static_cast<float>(now) * size), nowTo = edge(static_cast<float>(now + 1) * size);
    const std::uint32_t colour = c->onMain ? p.on : p.text;
    if (cut)
        dl.fill({nowFrom, box.y, nowTo - nowFrom, box.h}, faded(colour, 0.22f));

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

    // What the groove changes, in its row's colour: a band on top, and the step's background, brighter as it plays
    if (grooves)
        for (int i = 0; i < std::min(grid.steps(), GrooveView::kMaxSlices); ++i)
            if (const auto& s = g.slices[static_cast<std::size_t>(i)]; s.row >= 0)
            {
                constexpr float kBand = 4;
                const std::uint32_t row = 0xFF000000u | kGrooveLook[static_cast<std::size_t>(int{s.row})].rgb;
                const float x = edge(grid.stepTop(i)), w = edge(grid.stepEnd(i)) - x;
                dl.fill({x, box.y, w, kBand}, row);
                dl.fill({x, box.y + kBand, w, box.h - kBand}, faded(row, i == grid.stepAt(place) ? 0.45f : 0.32f));
            }

    const float middle = box.y + box.h * 0.5f, reach = box.h * 0.5f - 4;
    // On SLICE, the round as it sounds: each slice at the take's own speed, its gap filled and fainter
    const float column = roundShare(*c) / box.w / (c->sliced && c->speed > 0 ? c->speed : 1.0f);
    dl.wave(box.x, middle, reach, WaveSide::Both);
    for (int i = 0; static_cast<float>(i) < box.w; ++i)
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
        const float from = playedShare(*c, beat / c->roundBeats);
        const auto part = sound.silent ? base::WaveColumn{} : takePart(view.sliceWave, from, from + column);
        waveColumn(dl, part, {view.waveStyle, colour}, sound.filled ? 0.5f : 1.0f);
    }

    const bool shown = steps(view) ? cut : c->sliced;
    for (int i = 0; i < slices; ++i)
    {
        const float beat = static_cast<float>(i) * size;
        markerLine(dl, ctx, edge(beat), box.y, box.h, beat, shown ? 1 : 0.4f);
    }
    if (showsPlace(*c))
        dl.fill({box.x + progress * box.w - 1, box.y, 2, box.h}, p.text);
}
} // namespace gui::home
