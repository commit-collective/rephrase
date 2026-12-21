#include "gui/screens/home/FxChainView.h"

#include "gui/screens/home/HomeLayout.h"
#include "gui/theme/Theme.h"

#include <cstdio>

namespace gui::home
{
void fxChainView(DrawList& dl, const HomeView& view, const UiContext& ctx)
{
    const auto& p = ctx.palette;
    constexpr float kPad = 10, kBarW = 90, kBarH = 6;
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
        const float top = b.y + b.h * 0.32f, low = b.y + b.h * 0.72f, right = b.x + b.w - kPad;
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
        const RectF bar{right - kBarW, top - kBarH * 0.5f, kBarW, kBarH};
        dl.fill(bar, p.line);
        dl.fill({bar.x, bar.y, kBarW * t.amount, kBarH}, lit ? (main ? p.on : p.accent) : p.muted);
    }
}
} // namespace gui::home
