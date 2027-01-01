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

// Violet where the browse knob is. The other column keeps a light row where it was.
void row(DrawList& dl, const RectF& r, bool focus, bool active, const UiContext& ctx)
{
    const auto& p = ctx.palette;
    dl.fill(r, focus ? p.unlit : p.surface);
    dl.stroke(r, focus && active ? p.accent : p.line,
              static_cast<float>(focus && active ? tk::borderFocus : tk::borderHairline));
}

// + on what opens, - on what is open
void mark(DrawList& dl, float x, float y, bool open, std::uint32_t colour)
{
    constexpr float kSize = 10, kThick = 2;
    dl.fill({x, y - kThick / 2, kSize, kThick}, colour);
    if (! open)
        dl.fill({x + (kSize - kThick) / 2, y - kSize / 2, kThick, kSize}, colour);
}

void side(DrawList& dl, const LibraryView& view, const UiContext& ctx)
{
    const auto& p = ctx.palette;
    constexpr float kPad = 12, kIndent = 12, kMark = 20;
    for (std::size_t i = 0; i < view.side.size(); ++i)
    {
        const auto& s = view.side[i];
        const RectF r = rectOf(sideBox(static_cast<int>(i)));
        row(dl, r, s.chosen, ! view.inTracks, ctx);
        const auto colour = s.drive || s.chosen ? p.text : p.muted;
        const float y = r.y + r.h * 0.5f;
        float in = kPad + (s.drive ? 0 : kIndent * static_cast<float>(1 + s.indent));
        if (s.mark != SideRow::Mark::None)
        {
            mark(dl, r.x + in, y, s.mark == SideRow::Mark::Open, colour);
            in += kMark;
        }
        float out = kPad;
        if (! s.count.empty())
        {
            dl.text(r.right() - kPad, y, Align::Right, TextStyleId::Label, p.muted, s.count);
            out += ctx.measure(TextStyleId::Label, s.count) + 8;
        }
        const auto style = s.drive ? TextStyleId::BodyStrong : TextStyleId::Body;
        dl.text(r.x + in, y, Align::Left, style, colour, fitted(ctx.measure, style, s.name, r.w - in - out));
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
        row(dl, r, view.inTracks && view.top + static_cast<int>(i) == view.focus, true, ctx);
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
    if (! view.hint.empty())
        dl.text(kListX + kListW * 0.5f, kListTop + kListH * 0.5f, Align::Centre, TextStyleId::Label, p.muted,
                view.hint);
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
