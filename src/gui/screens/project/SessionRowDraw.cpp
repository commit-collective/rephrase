#include "gui/screens/project/SessionRowDraw.h"

#include "gui/core/FitText.h"
#include "gui/theme/Theme.h"

namespace gui::project
{
namespace tk = ::gui::tokens;

void sessionRow(DrawList& dl, const SessionRow& s, const RectF& r, bool focus, const UiContext& ctx)
{
    const auto& p = ctx.palette;
    constexpr float kNumberX = 14, kNameX = 78, kTakesW = 96, kPad = 14;
    const float y = r.y + r.h * 0.5f;
    dl.fill(r, focus ? p.unlit : p.surface);
    dl.stroke(r, focus ? p.accent : p.line, static_cast<float>(focus ? tk::borderFocus : tk::borderHairline));
    dl.text(r.x + kNumberX, y, Align::Left, TextStyleId::Value, s.current ? p.on : p.muted, s.number);
    constexpr auto kStyle = TextStyleId::Heading;
    const float room = r.w - kNameX - kTakesW - kPad - (s.end.empty() ? 0 : ctx.measure(kStyle, s.end));
    dl.text(r.x + kNameX, y, Align::Left, kStyle,
            s.current          ? p.on
            : s.named || focus ? p.text
                               : p.muted,
            fitted(ctx.measure, kStyle, s.name, room) + s.end);
    dl.text(r.x + r.w - kPad, y, Align::Right, TextStyleId::Label, p.muted, s.takes);
}
} // namespace gui::project
