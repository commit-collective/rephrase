#include "gui/screens/library/LibraryScreen.h"

#include "gui/core/FitText.h"
#include "gui/screens/home/HomeScreen.h"
#include "gui/screens/home/LaneDraw.h"
#include "gui/screens/library/LibraryLayout.h"
#include "gui/theme/Theme.h"

namespace gui::library
{
namespace tk = ::gui::tokens;

namespace
{
using home::rectOf;

void row(DrawList& dl, const RectF& r, bool focus, const UiContext& ctx)
{
    const auto& p = ctx.palette;
    dl.fill(r, focus ? p.unlit : p.surface);
    dl.stroke(r, focus ? p.accent : p.line, static_cast<float>(focus ? tk::borderFocus : tk::borderHairline));
}

void side(DrawList& dl, const LibraryView& view, const UiContext& ctx)
{
    const auto& p = ctx.palette;
    constexpr float kPad = 12, kIndent = 12;
    for (std::size_t i = 0; i < view.side.size(); ++i)
    {
        const auto& s = view.side[i];
        const RectF r = rectOf(sideBox(static_cast<int>(i)));
        row(dl, r, s.chosen, ctx);
        const float in = kPad + (s.drive ? 0 : kIndent * static_cast<float>(1 + s.indent));
        const auto style = s.drive ? TextStyleId::BodyStrong : TextStyleId::Body;
        dl.text(r.x + in, r.y + r.h * 0.5f, Align::Left, style, s.drive || s.chosen ? p.text : p.muted,
                fitted(ctx.measure, style, s.name, r.w - in - kPad));
    }
}

void tracks(DrawList& dl, const LibraryView& view, const UiContext& ctx)
{
    const auto& p = ctx.palette;
    constexpr float kPad = 14, kLengthW = 58, kBpmW = 66, kGap = 12;
    for (std::size_t i = 0; i < view.tracks.size(); ++i)
    {
        const auto& t = view.tracks[i];
        const RectF r = rectOf(trackBox(static_cast<int>(i)));
        row(dl, r, view.top + static_cast<int>(i) == view.focus, ctx);
        const float y = r.y + r.h * 0.5f, right = r.x + r.w - kPad;
        const float room = r.w - 2 * kPad - kLengthW - kBpmW - kGap;
        const bool two = ! t.artist.empty();
        dl.text(r.x + kPad, two ? y - 9 : y, Align::Left, TextStyleId::BodyStrong, t.loaded ? p.accent : p.text,
                fitted(ctx.measure, TextStyleId::BodyStrong, t.title, room));
        if (two)
            dl.text(r.x + kPad, y + 11, Align::Left, TextStyleId::Label, p.muted,
                    fitted(ctx.measure, TextStyleId::Label, t.artist, room));
        dl.text(right - kLengthW, y, Align::Right, TextStyleId::ValueS, p.text, t.bpm);
        dl.text(right, y, Align::Right, TextStyleId::ValueS, p.muted, t.length);
    }
    if (view.count <= kVisibleRows)
        return;
    const float share = kBar.h / static_cast<float>(view.count);
    const float h = std::max(share * kVisibleRows, 12.0f); // still seen in a list of thousands
    const float at = static_cast<float>(view.top) / static_cast<float>(view.count - kVisibleRows);
    dl.fill(rectOf(kBar), p.unlit);
    dl.fill({kBar.x, kBar.y + (kBar.h - h) * at, kBar.w, h}, p.muted);
}
} // namespace

void build(DrawList& dl, const LibraryView& view, const home::HomeView& home, const UiContext& ctx)
{
    home::pageAround(dl, home, {"LIBRARY", view.status, view.total, home::kScreenRight}, ctx);
    side(dl, view, ctx);
    tracks(dl, view, ctx);
}
} // namespace gui::library
