#include "gui/screens/home/FxChainView.h"

#include "gui/screens/home/HomeLayout.h"
#include "gui/theme/Theme.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace gui::home
{
namespace
{
// One layer of a picture, columns of the same height as one
void spans(DrawList& dl, const Box& b, const std::array<FxSpan, kFxPicturePx>& s, std::uint32_t colour)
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

void picture(DrawList& dl, const Box& b, const FxTile& t, std::uint32_t front, const UiContext& ctx)
{
    const auto& p = ctx.palette;
    const auto thin = static_cast<float>(::gui::tokens::borderHairline);
    dl.fill({b.x - 1, b.y - 1, b.w + 2, b.h + 2}, p.unlit);
    for (int i = 1; i < t.picture.parts; ++i)
        dl.fill({b.x + std::round(b.w * static_cast<float>(i) / static_cast<float>(t.picture.parts)), b.y, thin, b.h},
                p.line);
    if (t.picture.base >= 0)
        dl.fill({b.x, b.y + std::round((1 - t.picture.base) * b.h), b.w, thin}, p.line);
    spans(dl, b, t.picture.back, ::gui::theme::withOpacity(p.muted, 0.5f));
    spans(dl, b, t.picture.front, front);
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
    caption(kFxMainTile, view.mainFxOn ? "MAIN \xC2\xB7 ON" : "MAIN \xC2\xB7 OFF", view.mainFxOn ? p.on : p.muted);

    for (int i = 0; i < kFxTiles; ++i)
    {
        const Box b = fxTileBox(i);
        const RectF box{b.x, b.y, b.w, b.h};
        const auto& t = view.fx[static_cast<std::size_t>(i)];
        const bool main = i == kFxMainTile, chosen = i == view.fxTile;
        const bool lit = main ? view.mainFxOn : take && ! t.empty;
        dl.stroke(box, chosen ? p.accent : p.line,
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
