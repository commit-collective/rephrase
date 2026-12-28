#include "gui/screens/home/GridLanes.h"

#include "gui/core/FitText.h"
#include "gui/screens/home/HomeLayout.h"
#include "gui/screens/home/LaneDraw.h"
#include "gui/screens/home/LoopView.h"
#include "gui/screens/home/PadDraw.h"
#include "gui/screens/home/WaveDraw.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace gui::home
{
namespace
{
namespace tk = ::gui::tokens;

constexpr float kTakeNameW = 170; // every take's name covers as much of its line
constexpr float kLabelH = 14;     // a lane's caption, over its waveform

void deckLane(DrawList& dl, const HomeView& view, const UiContext& ctx, const TimelineView::Lane& l, const RectF& r)
{
    const auto& p = ctx.palette;
    const auto& t = view.timeline;
    const auto& d = view.link.decks[static_cast<std::size_t>(l.number - 1)];
    const Axis a = axisOf(t, r, t.intoPx);
    dl.fill(r, p.unlit);
    char text[48];
    if (! l.live) // only cueing: its waveform thin, under what it is
    {
        trackWave(dl, view, p, l, a, r);
        dl.fill(r, withAlpha(p.bg, 0.55f));
        std::snprintf(text, sizeof text, "%d  CUEING, NOT LIVE YET", l.number);
    }
    else
    {
        const RectF body{r.x, r.y + kLabelH, r.w, r.h - kLabelH};
        if (l.beats)
            beatGrid(dl, p, t, axisOf(t, r, l.intoPx), body, l.phase, l.bar, l.beatScale);
        if (l.input)
        {
            inputWave(dl, view, p, &l, a, body);
            if (showsLineIn(&l))
                waveTag(dl, ctx, body, Align::Left, "LINE IN", ctx.palette.text);
        }
        else
            trackWave(dl, view, p, l, a, body);
        if (d.tempo > 0)
            std::snprintf(text, sizeof text, "%d  %s  %.1f", l.number, d.model.data(), d.tempo);
        else
            std::snprintf(text, sizeof text, "%d  %s", l.number, d.model.data());
    }
    const float y = l.live ? r.y + kLabelH * 0.5f + 1 : r.y + r.h * 0.5f;
    dl.text(r.x + 5, y, Align::Left, TextStyleId::Caption, l.live ? p.text : p.muted, text);
    if (l.master)
        dl.text(r.x + r.w - 5, y, Align::Right, TextStyleId::Caption, p.master, "MASTER");
    if (l.input)
        insideStroke(dl, r, p.danger, static_cast<float>(tk::borderFocus)); // the input deck: red, as REC
    if (view.browseDeck == l.number)
        browseMark(dl, r, p);
}

// A take's line: a block for each of its rounds, so where its loop starts again shows without a waveform. The round
// that plays now is the bright one. What is still to come is amber.
void takeClip(DrawList& dl, const UiContext& ctx, const Axis& a, const TimelineView::Clip& c, const RectF& row)
{
    using K = TimelineView::Clip::Kind;
    const auto& p = ctx.palette;
    const float right = row.x + row.w, x0 = std::max(a.x(c.from), row.x), x1 = std::min(a.x(c.to), right);
    if (x1 - x0 < 1)
        return;
    if (c.kind == K::Cut) // the cue before a recording is for A
        return;
    std::uint32_t ink = c.onMain ? p.on : p.text;
    if (c.kind != K::Plays)
    {
        const RectF r{x0, row.y, x1 - x0, row.h};
        if (c.kind == K::Recording)
            dl.fill(r, p.danger);
        else
            insideStroke(dl, r, p.danger, 1);
    }
    else
    {
        const bool later = c.roundStart > 0;
        if (later)
            ink = p.warn;
        const float alpha = c.silent ? 0.35f : 1.0f, round = std::max(c.roundBeats, 0.25f);
        const bool apart = round * a.perBeat >= 6; // else the rounds are too short to tell apart
        const float step = apart ? round : c.to - c.from;
        const float first = apart ? c.roundStart + std::floor((c.from - c.roundStart) / round) * round : c.from;
        const int count = step > 0 ? static_cast<int>(std::ceil((c.to - first) / step)) : 0;
        for (int i = 0; i < count; ++i)
        {
            const float b = first + static_cast<float>(i) * step;
            const float from = std::max(a.x(b), x0), to = std::min(a.x(b + step) - (apart ? 3.0f : 0.0f), x1);
            if (to - from < 1)
                continue;
            const RectF r{from, row.y, to - from, row.h};
            const bool now = ! later && ! c.silent && b <= 0 && b + step > 0;
            dl.fill(r, withAlpha(ink, now ? 1.0f : 0.3f * alpha));
            if (! now)
                insideStroke(dl, r, withAlpha(ink, 0.6f * alpha), 1);
        }
    }
}

void takeLines(DrawList& dl, const HomeView& view, const UiContext& ctx, const Axis& a, const Box& takes)
{
    const auto& p = ctx.palette;
    const auto& t = view.timeline;
    int named = -1; // the row whose number is drawn: once for each take, however many clips it has
    for (int i = 0; i < t.clipCount; ++i)
    {
        const auto& c = t.clips[static_cast<std::size_t>(i)];
        const Box b = rowBox(takes, t.rowCount, c.row);
        const bool selected = c.pad - 1 == view.takes.selected;
        if (named != c.row)
        {
            named = c.row;
            if (selected)
                dl.fill({b.x, b.y, b.w, b.h}, p.surface);
            // Beside the grid, where nothing scrolls over it
            dl.text(b.x - 6, b.y + b.h * 0.5f, Align::Right, TextStyleId::Label, selected ? p.accent : p.text,
                    std::to_string(c.pad));
        }
        takeClip(dl, ctx, a, c, {b.x, b.y + 2, b.w, b.h - 4});
    }
    // The names last, so no clip of the row covers its own
    named = -1;
    for (int i = 0; i < t.clipCount; ++i)
    {
        const auto& c = t.clips[static_cast<std::size_t>(i)];
        if (named == c.row)
            continue;
        named = c.row;
        const auto& title = view.takes.cells[static_cast<std::size_t>(c.pad - 1)].title;
        const Box b = rowBox(takes, t.rowCount, c.row);
        const bool selected = c.pad - 1 == view.takes.selected;
        dl.fill({b.x, b.y, kTakeNameW, b.h}, withAlpha(p.bg, 0.8f));
        padName(dl, ctx, title.empty() ? "TAKE " + std::to_string(c.pad) : title, b.x + tk::space[2], b.y + b.h * 0.5f,
                kTakeNameW - 2 * tk::space[2], selected, selected ? p.accent : p.text, false);
    }
}
} // namespace

void gridLanes(DrawList& dl, const HomeView& view, const UiContext& ctx)
{
    const auto& p = ctx.palette;
    const auto& t = view.timeline;
    const GridBoxes g = gridBoxes(t, view.link.lineIn);
    const RectF all = rectOf(kGridBox), main = rectOf(g.main);
    const Axis a = axisOf(t, all, t.intoPx);

    if (g.lineIn.h > 0)
    {
        const RectF r = rectOf(g.lineIn);
        dl.fill(r, p.unlit);
        if (t.counting || (t.beats && view.sampling))
            beatGrid(dl, p, t, a, r, t.phase, t.bar);
        inputWave(dl, view, p, nullptr, a, r);
        waveTag(dl, ctx, r, Align::Left, "LINE IN", ctx.palette.text);
    }
    bool any = g.lineIn.h > 0, browsed = false;
    for (int i = 0; i < t.laneCount; ++i)
        if (const auto& l = t.lanes[static_cast<std::size_t>(i)]; g.lanes[static_cast<std::size_t>(i)].h > 0)
        {
            deckLane(dl, view, ctx, l, rectOf(g.lanes[static_cast<std::size_t>(i)]));
            any = true;
            browsed = browsed || view.browseDeck == l.number;
        }
    if (! any)
        dl.text(all.x + all.w * 0.5f, all.y + 40, Align::Centre, TextStyleId::Label, p.muted,
                t.laneCount == 0 ? "NO DECKS ON THE LINK" : "NO DECK IS PLAYING");
    takeLines(dl, view, ctx, a, g.takes);

    dl.fill(main, p.unlit);
    if (t.counting)
        beatGrid(dl, p, t, a, main, t.phase, t.bar);
    pastWave(dl, view, t.output, p.on, a, main);
    waveTag(dl, ctx, main, Align::Left, "MAIN", ctx.palette.text);
    if (view.loop.over()) // the decks and MAIN are heard, the takes are not
    {
        playhead(dl, a.nowX, all.y, g.takes.y, p.text);
        dl.fill({a.nowX - 1, g.takes.y, 2, g.takes.h}, takeHeadInk(view, p));
        playhead(dl, a.nowX, main.y, main.y + main.h, p.text);
    }
    else
        playhead(dl, a.nowX, all.y, all.y + all.h, p.text);

    if (view.browseDeck != 0 && ! browsed) // the cursor is on a deck without a lane
    {
        const std::string text = "DECK " + std::to_string(view.browseDeck) + " IS NOT PLAYING";
        const float w = ctx.measure(TextStyleId::Label, text) + 2 * tk::space[3];
        const RectF tag{all.x + (all.w - w) * 0.5f, all.y + 28, w, 24};
        dl.fill(tag, p.bg);
        dl.text(tag.x + tag.w * 0.5f, tag.y + tag.h * 0.5f, Align::Centre, TextStyleId::Label, p.text, text);
        browseMark(dl, tag, p);
    }
}
} // namespace gui::home
