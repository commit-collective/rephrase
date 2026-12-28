#include "gui/screens/dialog/Dialog.h"

#include "gui/core/Control.h"
#include "gui/core/FitText.h"

namespace gui::dialog
{
namespace tk = ::gui::tokens;

void draw(DrawList& dl, const DialogView& d, const UiContext& ctx)
{
    const auto& p = ctx.palette;
    constexpr RectF box{kDialogBox.x, kDialogBox.y, kDialogBox.w, kDialogBox.h};
    constexpr float kPad = 12;
    const float centre = box.x + box.w * 0.5f;
    dl.fill({0, 0, static_cast<float>(tk::canvasWidth), static_cast<float>(tk::canvasHeight)},
            ::gui::theme::withOpacity(p.bg, 0.7f));
    dl.fill(box, p.bg);
    dl.stroke(box, p.text, static_cast<float>(tk::borderHairline));
    dl.text(centre, box.y + 36, Align::Centre, TextStyleId::Heading, p.text,
            fitted(ctx.measure, TextStyleId::Heading, d.title, box.w - 2 * kPad));
    dl.text(centre, box.y + 76, Align::Centre, TextStyleId::BodyStrong, p.muted, d.text);
    for (std::size_t i = 0; i < d.choices.size(); ++i)
    {
        const bool focus = static_cast<int>(i) == d.focus;
        const auto at = choiceBox(static_cast<int>(i), static_cast<int>(d.choices.size()));
        const RectF b{at.x, at.y, at.w, at.h};
        if (focus)
            controlFill(dl, b, p.unlit);
        controlFrame(dl, b, focus ? p.accent : p.line,
                     static_cast<float>(focus ? tk::borderFocus : tk::borderHairline));
        dl.text(b.x + b.w * 0.5f, b.y + b.h * 0.5f, Align::Centre, TextStyleId::Heading, focus ? p.text : p.muted,
                d.choices[i]);
    }
}
} // namespace gui::dialog
