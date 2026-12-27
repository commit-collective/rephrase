#include "gui/screens/home/FxChainView.h"

#include "gui/core/Control.h"
#include "gui/screens/home/HomeLayout.h"
#include "gui/theme/Theme.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <span>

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
} // namespace

void fxChainView(DrawList& dl, const HomeView& view, const UiContext& ctx)
{
    const auto& p = ctx.palette;
    constexpr float kPad = kFxPad;
    const auto caption = [&](int tile, const char* text, std::uint32_t colour)
    {
        const Box b = fxTileBox(tile);
        dl.text(b.x, b.y - kFxCaptionH + 6, Align::Left, TextStyleId::Label, colour, text);
    };
    char text[24] = "NO TAKE";
    const int sel = view.takes.selected;
    const bool take = sel >= 0 && sel < static_cast<int>(view.takes.cells.size()) &&
                      view.takes.cells[static_cast<std::size_t>(sel)].state != TakeCell::State::Empty;
    if (take)
        std::snprintf(text, sizeof text, "TAKE %d", sel + 1);
    caption(0, text, take ? p.text : p.muted);
    caption(kFxMainTile, view.mainFx.on ? "MAIN \xC2\xB7 ON" : "MAIN \xC2\xB7 OFF", view.mainFx.on ? p.on : p.muted);

    for (int i = 0; i < kFxTiles; ++i)
    {
        const Box b = fxTileBox(i);
        const RectF box{b.x, b.y, b.w, b.h};
        const auto& t = view.fx[static_cast<std::size_t>(i)];
        const bool main = i == kFxMainTile, chosen = i == view.fxTile;
        const bool lit = main ? view.mainFx.on : take && ! t.empty;
        controlFrame(dl, box, chosen ? p.accent : p.line,
                     static_cast<float>(chosen ? ::gui::tokens::borderFocus : ::gui::tokens::borderHairline));
        const float top = b.y + b.h * 0.32f, low = b.y + b.h * 0.72f;
        if (! main)
        {
            std::snprintf(text, sizeof text, "%d", i + 1);
            dl.text(b.x + kPad, top, Align::Left, TextStyleId::Label, p.muted, text);
        }
        const float x = b.x + kPad + (main ? 0.0f : 20.0f);
        if (! main && ! take)
            continue;
        dl.text(x, top, Align::Left, TextStyleId::Heading, lit ? p.text : p.muted, t.name);
        if (t.empty)
            continue;
        dl.text(x, low, Align::Left, TextStyleId::Label, p.muted, t.knobs);
        const auto colour = lit ? (main ? p.on : p.accent) : p.muted;
        picture(dl, fxPictureBox(i), t, colour, ctx);
        const Box bar = fxAmountBox(i);
        const float full = std::round(bar.h * t.amount);
        dl.fill({bar.x, bar.y, bar.w, bar.h}, p.line);
        dl.fill({bar.x, bar.y + bar.h - full, bar.w, full}, colour);
    }
}
} // namespace gui::home
