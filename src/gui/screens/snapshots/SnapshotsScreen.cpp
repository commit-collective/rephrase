#include "gui/screens/snapshots/SnapshotsScreen.h"

#include "gui/core/Button.h"
#include "gui/core/FitText.h"
#include "gui/screens/home/LaneDraw.h"
#include "gui/screens/home/SnapshotDraw.h"
#include "gui/screens/snapshots/SnapshotsLayout.h"
#include "gui/theme/Theme.h"

#include <bit>
#include <string>

namespace gui::snapshots
{
namespace tk = ::gui::tokens;

namespace
{
using home::rectOf;

void ranges(DrawList& dl, const SnapshotsView& s, const UiContext& ctx)
{
    const auto& p = ctx.palette;
    for (int i = 0; i < SnapshotsView::kPages; ++i)
    {
        const bool shown = i == s.page, any = s.any[static_cast<std::size_t>(i)];
        const bool armed = s.armed >= 0 && s.armed / SnapshotsView::kKeys == i;
        const RectF r = rectOf(rangeBox(i));
        button(dl, p, r, home::snapshotRange(i), {shown ? p.text : 0, armed ? p.warn : 0, shown || any || armed});
        if (armed)
            controlFrame(dl, r, p.warn, static_cast<float>(tk::borderFocus));
    }
}

void card(DrawList& dl, const SnapshotsView& s, int key, bool focus, const UiContext& ctx)
{
    const auto& p = ctx.palette;
    const auto& c = s.cells[static_cast<std::size_t>(key)];
    const RectF r = rectOf(cardBox(key));
    const int index = s.page * SnapshotsView::kKeys + key;
    const bool armed = index == s.armed, current = index == s.current;
    if (c.stored)
        dl.fill(r, current ? home::withAlpha(p.on, 0.14f) : p.surface);
    if (focus)
        dl.fill(r, p.unlit);
    dl.stroke(r,
              focus      ? p.text
              : armed    ? p.warn
              : current  ? p.on
              : c.stored ? p.muted
                         : p.line,
              static_cast<float>(focus || armed || current ? tk::borderFocus : tk::borderHairline));
    dl.text(r.x + 9, r.y + 17, Align::Left, TextStyleId::Value,
            armed      ? p.warn
            : current  ? p.on
            : c.stored ? p.text
                       : p.muted,
            std::to_string(index + 1));
    if (! c.stored)
        return;
    constexpr float kDot = 14, kPitch = 17;
    home::snapshotPads(dl, c, p, r.x + (r.w - 3 * kPitch - kDot) * 0.5f, r.y + 35, kDot, kPitch);
    std::string says = armed ? home::snapshotWait(s) : std::to_string(std::popcount(c.stays | c.comesIn)) + " PLAY";
    if (ctx.measure(TextStyleId::Label, says) > r.w)
        says = says.substr(0, says.rfind(' ')); // IN 16
    dl.text(r.x + r.w * 0.5f, r.y + r.h - 11, Align::Centre, TextStyleId::Label, armed ? p.warn : p.muted, says);
}
} // namespace

void build(DrawList& dl, int focus, const home::HomeView& home, const UiContext& ctx)
{
    const auto& p = ctx.palette;
    const auto& s = home.snapshots;
    home::pageAround(dl, home, {"SNAPSHOTS", {}, {}, kRangesLeft - tk::space[4]}, ctx);
    ranges(dl, s, ctx);
    for (int i = 0; i < SnapshotsView::kKeys; ++i)
        card(dl, s, i, i == focus, ctx);
    const bool stored = s.cells[static_cast<std::size_t>(focus)].stored;
    const bool armed = s.armed == s.page * SnapshotsView::kKeys + focus;
    button(dl, p, rectOf(keyBox(Key::Arm)), ! stored ? "STORE" : armed ? "CANCEL" : "RECALL", {armed ? p.warn : p.on});
    button(dl, p, rectOf(keyBox(Key::StoreOver)), "STORE OVER", {0, 0, stored});
    button(dl, p, rectOf(keyBox(Key::Delete)), "DELETE", {0, p.danger, stored});
}
} // namespace gui::snapshots
