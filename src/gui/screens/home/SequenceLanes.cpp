#include "gui/screens/home/SequenceLanes.h"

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
using W = SequenceView::Wait;

constexpr float kTallRow = 36; // a row with room for two lines

float beatX(const SequenceView& s, float beats)
{
    return std::floor(kSequenceBox.x + beats * kSequenceBox.w / s.beats);
}

// The bars' numbers over the rows, and a faint line down from each. A long sequence numbers every other bar, or fewer.
void bars(DrawList& dl, const SequenceView& s, const UiContext& ctx)
{
    const auto& p = ctx.palette;
    const int count = static_cast<int>(s.beats) / 4, now = static_cast<int>(s.at) / 4;
    int step = 1;
    while (static_cast<float>(step) * kSequenceBox.w / static_cast<float>(count) < 24)
        step *= 2;
    for (int bar = 0; bar < count; bar += step)
    {
        const float x = beatX(s, static_cast<float>(4 * bar)),
                    right = beatX(s, static_cast<float>(4 * std::min(bar + step, count)));
        const bool current = s.moves && now >= bar && now < bar + step;
        dl.fill({x, kSequenceBox.y, right - x - 2, kSequenceBarH}, current ? p.text : p.surface);
        dl.text(x + (right - x - 2) * 0.5f, kSequenceBox.y + kSequenceBarH * 0.5f, Align::Centre, TextStyleId::Caption,
                current ? p.bg : p.muted, std::to_string(bar + 1));
        dl.fill({x, kSequenceRows.y, 1, kSequenceRows.h}, p.unlit);
    }
}

// A take's loops one after the other, each a block of its own. The one that plays now is lit.
void passes(DrawList& dl, const SequenceView& s, const SequenceView::Row& row, const TakeCell& cell, WaveStyle style,
            const UiContext& ctx, const Box& r)
{
    const auto& p = ctx.palette;
    const std::uint32_t ink = cell.onMain ? p.on : p.text;
    const float perRound = row.round * kSequenceBox.w / s.beats;
    constexpr float kInset = 5;
    if (perRound < 6) // too short to tell apart
    {
        dl.fill({kSequenceBox.x, r.y, kSequenceBox.w, r.h}, withAlpha(ink, 0.12f));
        takeWave(dl, cell, cell.overview, {kSequenceBox.x, r.y + kInset, kSequenceBox.w, r.h - 2 * kInset},
                 beatX(s, row.first), perRound, {style, ink}, row.heard ? 0.8f : 0.35f);
        return;
    }
    const int count = static_cast<int>(std::ceil((s.beats - row.first) / row.round));
    for (int i = 0; i < count; ++i)
    {
        const float from = row.first + static_cast<float>(i) * row.round, to = from + row.round;
        const float x0 = beatX(s, std::max(from, 0.0f)), x1 = beatX(s, std::min(to, s.beats)) - 3;
        if (x1 - x0 < 1)
            continue;
        const bool now = row.heard && s.at >= from && s.at < to;
        const RectF block{x0, r.y, x1 - x0, r.h};
        dl.fill(block, withAlpha(ink, now ? 0.35f : 0.1f));
        takeWave(dl, cell, cell.overview, {x0, r.y + kInset, x1 - x0, r.h - 2 * kInset}, beatX(s, from), perRound,
                 {style, ink},
                 now         ? 1.0f
                 : row.heard ? 0.45f
                             : 0.3f);
        insideStroke(dl, block, now ? ink : withAlpha(ink, 0.45f),
                     static_cast<float>(now ? tk::borderFocus : tk::borderHairline));
    }
}

std::string waitText(const SequenceView::Row& row)
{
    char text[32];
    const int beats = std::max(static_cast<int>(std::ceil(row.waitBeats)), 1);
    switch (row.wait)
    {
    case W::None:
        break;
    case W::Records:
        if (row.waitBeats < 0)
            return "WAITS FOR BEATS";
        std::snprintf(text, sizeof text, "REC IN %d", beats);
        return text;
    case W::Recording:
        std::snprintf(text, sizeof text, "REC, %d LEFT", beats);
        return text;
    case W::Starts:
        std::snprintf(text, sizeof text, "IN %d %s", beats, beats == 1 ? "BEAT" : "BEATS");
        return text;
    case W::Stops:
        return "STOPS";
    case W::DropsIn:
        return "DROPS IN";
    case W::DropsOut:
        return "DROPS OUT";
    }
    return {};
}

// What comes, at its place: amber for a start, red for a recording, which fills up to now
void waiting(DrawList& dl, const SequenceView& s, const SequenceView::Row& row, const UiContext& ctx, const Box& r)
{
    const std::string text = waitText(row);
    if (text.empty())
        return;
    const auto& p = ctx.palette;
    const bool records = row.wait == W::Records || row.wait == W::Recording;
    const std::uint32_t colour = records ? p.danger : p.warn;
    const float x0 = beatX(s, row.from), x1 = beatX(s, row.to);
    if (x1 - x0 > 3)
    {
        const RectF block{x0, r.y, x1 - x0 - 3, r.h};
        dl.fill(block, p.bg);
        dl.fill(block, withAlpha(colour, 0.15f));
        if (row.wait == W::Recording)
            dl.fill({x0, r.y, std::clamp(beatX(s, s.at) - x0, 0.0f, block.w), r.h}, withAlpha(colour, 0.5f));
        insideStroke(dl, block, colour, static_cast<float>(tk::borderFocus));
    }
    const float w = ctx.measure(TextStyleId::Label, text) + 2 * tk::space[2];
    const float x = std::min(x0 + 3, kSequenceBox.x + kSequenceBox.w - w - 3);
    const RectF tag{x, r.y + r.h * 0.5f - 9, w, 18};
    dl.fill(tag, withAlpha(p.bg, 0.75f));
    dl.text(tag.x + tk::space[2], tag.y + 9, Align::Left, TextStyleId::Label, colour, text);
}

// At the row's left its pad, name and length, at its right how long MAIN has heard it the same way
void labels(DrawList& dl, const HomeView& view, const SequenceView::Row& row, const TakeCell& c, bool selected,
            const UiContext& ctx, const Box& r)
{
    const auto& p = ctx.palette;
    const bool tall = r.h >= kTallRow;
    constexpr float kNameX = 40;
    const float nameW = kSequenceBox.x - tk::space[2] - kNameX;
    const float top = tall ? r.y + r.h * 0.5f - 9 : r.y + r.h * 0.5f, under = r.y + r.h * 0.5f + 11;
    if (selected)
        dl.fill({kScreenLeft - 6, r.y, 3, r.h}, p.accent);
    dl.text(kScreenLeft, top, Align::Left, TextStyleId::Label, selected ? p.accent : p.muted,
            std::to_string(row.pad + 1));
    padName(dl, ctx, c.name.empty() ? std::string("TAKE ") + std::to_string(row.pad + 1) : c.name, kNameX, top, nameW,
            selected, p.text, false);
    if (tall && c.tempoOff)
        dl.text(kNameX, under, Align::Left, TextStyleId::Caption, p.warn, "TEMPO");
    else if (tall && c.state == TakeCell::State::Playing)
        dl.text(kNameX, under, Align::Left, TextStyleId::Caption, p.muted,
                beatsText(row.round) + (row.round == 1 ? " BEAT" : " BEATS"));
    if (c.onMain && c.heardBars > 0)
    {
        const std::uint32_t colour = c.stale ? p.warn : p.text;
        const float x = kSequenceBox.x + kSequenceBox.w + tk::space[2];
        dl.text(x, top, Align::Left, TextStyleId::Label, colour,
                std::to_string(c.heardBars) + (c.heardBars == 1 ? " BAR" : " BARS"));
        if (tall)
            dl.text(x, under, Align::Left, TextStyleId::Caption, c.stale ? p.warn : p.muted,
                    c.stale ? "TOO LONG" : "HEARD");
    }
    if (view.page == HomePage::None && view.takes.browseTake >= 0 &&
        &view.takes.cells[static_cast<std::size_t>(view.takes.browseTake)] == &c)
        browseMark(dl, {kScreenLeft - 4, r.y, kSequenceBox.x - kScreenLeft, r.h}, p);
}
} // namespace

void sequenceLanes(DrawList& dl, const HomeView& view, const UiContext& ctx)
{
    const auto& p = ctx.palette;
    const auto& s = view.sequence;
    bars(dl, s, ctx);
    for (int i = 0; i < s.rowCount; ++i)
    {
        const auto& row = s.rows[static_cast<std::size_t>(i)];
        const auto& c = view.takes.cells[static_cast<std::size_t>(row.pad)];
        const Box r = sequenceRowBox(s.rowCount, i);
        if (row.plays)
            passes(dl, s, row, c, view.waveStyle, ctx, r);
        waiting(dl, s, row, ctx, r);
        labels(dl, view, row, c, row.pad == view.takes.selected, ctx, r);
    }
    if (s.rowCount == 0)
        dl.text(kSequenceBox.x + kSequenceBox.w * 0.5f, kSequenceRows.y + kSequenceRows.h * 0.5f, Align::Centre,
                TextStyleId::Label, p.muted, "NO TAKE PLAYS");
    if (s.moves)
        playhead(dl, std::round(beatX(s, s.at)), kSequenceBox.y - 4, kContentBottom, takeHeadInk(view, p));
}
} // namespace gui::home
