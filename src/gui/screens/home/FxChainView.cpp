#include "gui/screens/home/FxChainView.h"

#include "gui/core/Control.h"
#include "gui/screens/home/HomeLayout.h"
#include "gui/screens/home/LaneDraw.h"
#include "gui/screens/home/LoopView.h"
#include "gui/screens/home/TakeShares.h"
#include "gui/screens/home/WaveDraw.h"
#include "gui/theme/Theme.h"

#include <algorithm>
#include <cmath>
#include <span>
#include <string>

namespace gui::home
{
namespace
{
constexpr float kLine = 2, kEdge = 1; // a curve's thickness, and the smooth edge of an area

// A smooth line along the columns `from` to `to`, at the height `at` gives each
template <typename At>
void line(DrawList& dl, const Box& b, std::size_t from, std::size_t to, float width, std::uint32_t colour, At&& at)
{
    std::array<float, kFxPicturePx + 1> ys;
    const auto y = [&](std::size_t i) { return b.y + (1 - at(i)) * b.h; };
    // Between two columns, halfway from one to the other
    ys[0] = y(from);
    for (std::size_t i = from + 1; i < to; ++i)
        ys[i - from] = 0.5f * (y(i - 1) + y(i));
    ys[to - from] = y(to - 1);
    dl.curve(b.x + static_cast<float>(from), 1, std::span(ys).first(to - from + 1), width, colour);
}

void bars(DrawList& dl, const Box& b, const FxLayer& s, std::uint32_t colour)
{
    for (std::size_t i = 0; i < s.size();)
    {
        std::size_t end = i + 1;
        while (end < s.size() && s[end] == s[i])
            ++end;
        if (s[i].hi > s[i].lo)
        {
            const float top = std::round((1 - s[i].hi) * b.h), bottom = std::round((1 - s[i].lo) * b.h);
            dl.fill({b.x + static_cast<float>(i), b.y + top, static_cast<float>(end - i), std::max(bottom - top, 1.0f)},
                    colour);
        }
        i = end;
    }
}

// One layer of a picture. The colour is opaque: a line drawn over its own area must not show.
void layer(DrawList& dl, const Box& b, const FxLayer& s, std::uint32_t colour)
{
    if (s.as == FxDraw::Line)
        return line(dl, b, 0, s.size(), kLine, colour, [&](std::size_t i) { return 0.5f * (s[i].lo + s[i].hi); });
    bars(dl, b, s, colour);
    if (s.as == FxDraw::Bars)
        return;
    for (std::size_t i = 0; i < s.size();) // each piece of the area on its own
    {
        std::size_t end = i;
        while (end < s.size() && s[end].hi > s[end].lo)
            ++end;
        if (end > i)
        {
            line(dl, b, i, end, kEdge, colour, [&](std::size_t k) { return s[k].hi; });
            line(dl, b, i, end, kEdge, colour, [&](std::size_t k) { return s[k].lo; });
        }
        i = end + 1;
    }
}

void picture(DrawList& dl, const Box& b, const FxTile& t, std::uint32_t front, const UiContext& ctx)
{
    using ::gui::theme::flattened;
    const auto& p = ctx.palette;
    const auto ground = flattened(p.bg, p.unlit);
    const auto thin = static_cast<float>(::gui::tokens::borderHairline);
    dl.fill({b.x - 1, b.y - 1, b.w + 2, b.h + 2}, p.unlit);
    for (int i = 1; i < t.picture.parts; ++i)
        dl.fill({b.x + std::round(b.w * static_cast<float>(i) / static_cast<float>(t.picture.parts)), b.y, thin, b.h},
                p.line);
    if (t.picture.base >= 0)
        dl.fill({b.x, b.y + std::round((1 - t.picture.base) * b.h), b.w, thin}, p.line);
    layer(dl, b, t.picture.back, flattened(ground, ::gui::theme::withOpacity(p.muted, 0.5f)));
    layer(dl, b, t.picture.front, flattened(ground, front));
    if (t.marker >= 0)
        dl.fill({b.x + std::floor(std::min(t.marker, 1.0f) * (b.w - 2)), b.y, 2, b.h}, p.text);
}

// The outline of a place with nothing in it
void dashedFrame(DrawList& dl, const Box& b, std::uint32_t colour)
{
    constexpr float kDash = 8, kStep = 14;
    const auto thin = static_cast<float>(::gui::tokens::borderHairline);
    const auto dashes = [&](float length, auto&& at)
    {
        const float inset = std::round(std::fmod(length - kDash, kStep) / 2);
        for (float d = inset; d + kDash <= length; d += kStep)
            at(d);
    };
    dashes(b.w,
           [&](float d)
           {
               dl.fill({b.x + d, b.y, kDash, thin}, colour);
               dl.fill({b.x + d, b.y + b.h - thin, kDash, thin}, colour);
           });
    dashes(b.h,
           [&](float d)
           {
               dl.fill({b.x, b.y + d, thin, kDash}, colour);
               dl.fill({b.x + b.w - thin, b.y + d, thin, kDash}, colour);
           });
}

// Behind, what effects made of a sound, and over that the sound before them, which lets it through. So what they add,
// what they take away and what they leave each have a colour.
constexpr float kDryAlpha = 0.5f;
void wetWave(DrawList& dl, const RectF& r, std::span<const base::WaveColumn> wet, std::uint32_t colour)
{
    waveIn(dl, r);
    for (const auto& column : wet) // one a pixel
        waveColumn(dl, column, {WaveStyle::Solid, colour}, 1.0f);
}

// MAIN's wave, one column a pixel. Ahead of the line is the round before, which the line writes over: dim.
void roundWave(DrawList& dl, const HomeView& view, const RectF& r, std::span<const base::WaveColumn> wave,
               std::uint32_t colour, float alpha)
{
    constexpr float kRoundBefore = 0.4f;
    const float line = view.loop.heard ? view.fxMain.progress * static_cast<float>(wave.size()) : r.w;
    waveIn(dl, r);
    for (std::size_t i = 0; i < wave.size(); ++i)
        waveColumn(dl, wave[i], {WaveStyle::Solid, colour},
                   static_cast<float>(i) < line ? alpha : alpha * kRoundBefore);
}

// MAIN's 16 beats. Without the effect both are the same, and one is enough.
void mainWave(DrawList& dl, const HomeView& view, const UiContext& ctx)
{
    const auto& p = ctx.palette;
    const RectF r = rectOf(fxMainWaveBox());
    if (view.mainFx.on)
        roundWave(dl, view, r, view.fxMain.wet, p.on, 1.0f);
    roundWave(dl, view, r, view.fxMain.dry, p.text, kDryAlpha);
    if (view.loop.heard)
        playheadIn(dl, r, view.fxMain.progress, p.text);
}

// The round the take plays: behind, what its effects made of it when it was last heard there, and over that the take as
// it was recorded.
void dryAndWet(DrawList& dl, const HomeView& view, const TakeCell* c, const UiContext& ctx)
{
    const auto& p = ctx.palette;
    const RectF r = rectOf(kFxWaveBox);
    if (c == nullptr)
    {
        dl.text(r.x + r.w / 2, r.y + r.h / 2, Align::Centre, TextStyleId::Label, p.muted, "A PAD SELECTS A TAKE");
        return;
    }
    const bool plays = c->state == TakeCell::State::Playing;
    const std::span<const base::WaveColumn> dry =
        plays ? std::span<const base::WaveColumn>(view.sliceWave) : std::span<const base::WaveColumn>(c->overview);
    const bool wet =
        plays && ! std::all_of(view.fx.begin(), view.fx.begin() + kFxMainTile, [](const FxTile& t) { return t.empty; });
    if (wet)
        wetWave(dl, r, view.fxWet, p.accent);
    const float step = roundShare(*c) / r.w;
    waveIn(dl, r);
    for (int i = 0; static_cast<float>(i) < r.w; ++i)
    {
        const float from = playedShare(*c, static_cast<float>(i) / r.w);
        takeColumn(dl, dry, from, from + step, {WaveStyle::Solid, p.text}, kDryAlpha);
    }
    if (plays && showsPlace(*c))
        playheadIn(dl, r, c->progress, takeHeadInk(view, p));
    float x = r.x + r.w;
    const auto label = [&](const char* text, std::uint32_t colour)
    {
        const float w = ctx.measure(TextStyleId::Label, text);
        dl.fill({x - w - 8, r.y, w + 8, 18}, p.bg);
        dl.text(x - 4, r.y + 9, Align::Right, TextStyleId::Label, colour, text);
        x -= w + 8;
    };
    if (wet)
        label("WET", p.accent);
    label("DRY", p.muted);
}
} // namespace

void fxChainView(DrawList& dl, const HomeView& view, const UiContext& ctx)
{
    const auto& p = ctx.palette;
    const int sel = view.takes.selected;
    const TakeCell* take = sel >= 0 && sel < static_cast<int>(view.takes.cells.size())
                               ? &view.takes.cells[static_cast<std::size_t>(sel)]
                               : nullptr;
    if (take != nullptr && take->state == TakeCell::State::Empty)
        take = nullptr;
    dryAndWet(dl, view, take, ctx);

    const auto thin = static_cast<float>(::gui::tokens::borderHairline);
    const Box whole = fxTileBox(kFxMainTile);
    dl.fill({std::round(kFxSplitX), whole.y, thin, whole.h}, p.line);
    controlFill(dl, {whole.x, whole.y, whole.w, whole.h}, ::gui::theme::withOpacity(p.on, 0.08f));
    const Box head = fxPictureBox(kFxMainTile);
    const float headY = whole.y + 26;
    dl.text(head.x, headY, Align::Left, TextStyleId::Heading, p.text, "MAIN");
    dl.text(head.x + head.w, headY, Align::Right, TextStyleId::Heading, view.mainFx.on ? p.on : p.muted,
            view.mainFx.on ? "ON" : "OFF");
    mainWave(dl, view, ctx);

    for (int i = 0; i < kFxTiles; ++i)
    {
        const Box b = fxTileBox(i), box = fxPictureBox(i), bar = fxAmountBox(i);
        const auto& t = view.fx[static_cast<std::size_t>(i)];
        const bool main = i == kFxMainTile, chosen = i == view.fxTile;
        const bool empty = ! main && (take == nullptr || t.empty);
        if (chosen || ! empty)
            controlFrame(dl, {b.x, b.y, b.w, b.h}, chosen ? p.accent : p.line,
                         static_cast<float>(chosen ? ::gui::tokens::borderFocus : ::gui::tokens::borderHairline));
        else
            dashedFrame(dl, b, p.line);
        const float nameY = box.y - 24;
        if (! main)
            dl.text(box.x + box.w, nameY, Align::Right, TextStyleId::Label, p.muted, std::to_string(i + 1));
        if (empty)
        {
            const float x = b.x + b.w / 2, y = b.y + b.h / 2;
            if (take == nullptr)
                continue;
            dl.text(x, y, Align::Centre, TextStyleId::Heading, p.muted, "EMPTY");
            if (chosen)
                dl.text(x, y + 26, Align::Centre, TextStyleId::Label, p.muted, "TURN EFFECT");
            continue;
        }
        const bool lit = ! main || view.mainFx.on;
        dl.text(box.x, nameY, Align::Left, TextStyleId::Heading, lit ? p.text : p.muted, t.name);
        const auto colour = lit ? (main ? p.on : p.accent) : p.muted;
        picture(dl, box, t, colour, ctx);
        const float amountY = bar.y - 16;
        dl.text(bar.x, amountY, Align::Left, TextStyleId::Label, p.muted, main ? "FX LEVEL" : "AMOUNT");
        dl.text(bar.x + bar.w, amountY, Align::Right, TextStyleId::Label, p.text,
                std::to_string(static_cast<int>(std::lround(t.amount * 100))) + "%");
        dl.fill({bar.x, bar.y, bar.w, bar.h}, p.line);
        dl.fill({bar.x, bar.y, std::round(bar.w * t.amount), bar.h}, colour);
    }
}
} // namespace gui::home
