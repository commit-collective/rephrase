#include "gui/screens/keyboard/KeyboardScreen.h"

#include "gui/core/Control.h"
#include "gui/core/FitText.h"
#include "gui/screens/keyboard/KeyboardLayout.h"
#include "gui/screens/status/StatusHeader.h"
#include "gui/theme/Theme.h"

#include <string>

namespace gui::keyboard
{
namespace tk = ::gui::tokens;

void KeyboardScreen::build(DrawList& dl, const KeyboardView& view, const home::HomeView& home,
                           const UiContext& ctx) const
{
    const auto& p = ctx.palette;
    constexpr auto kHairline = static_cast<float>(tk::borderHairline);
    dl.fill({0, 0, static_cast<float>(tk::canvasWidth), static_cast<float>(tk::canvasHeight)}, p.bg);
    status::statusHeader(dl, home, view.title, kKeysLeft, kKeysLeft + kKeysW, ctx);
    dl.fill({kKeysLeft, 52, kKeysW, kHairline}, p.line);

    // The text, with a bar where the next character goes
    constexpr float kPad = 16;
    constexpr RectF field{kTextBox.x, kTextBox.y, kTextBox.w, kTextBox.h};
    const float y = field.y + field.h * 0.5f;
    dl.fill(field, p.unlit);
    dl.stroke(field, p.line, kHairline);
    const bool empty = view.text.empty();
    const auto text = fittedEnd(ctx.measure, TextStyleId::Heading, view.text, field.w - 2 * kPad - 4);
    const float w = empty ? 0 : ctx.measure(TextStyleId::Heading, text);
    dl.fill({field.x + kPad + w + 2, field.y + 14, 2, field.h - 28}, p.accent);
    dl.text(field.x + kPad + (empty ? 10 : 0), y, Align::Left, TextStyleId::Heading, empty ? p.muted : p.text,
            empty ? fitted(ctx.measure, TextStyleId::Heading, view.placeholder, field.w - 2 * kPad - 10) : text);

    for (int i = 0; i < kKeys; ++i)
    {
        const auto key = keyOf(i);
        const auto cell = keyCell(i);
        const RectF box{cell.x + kKeyGap / 2, cell.y + kKeyGap / 2, cell.w - kKeyGap, cell.h - kKeyGap};
        const bool focus = i == view.focus;
        const bool lit = key.kind == KeyKind::Caps && view.capitals;
        if (focus || lit)
            controlFill(dl, box, p.unlit);
        controlFrame(dl, box, focus ? p.accent : p.line, focus ? static_cast<float>(tk::borderFocus) : kHairline);
        std::string label(key.label);
        if (key.kind == KeyKind::Character && ! view.capitals && label[0] >= 'A' && label[0] <= 'Z')
            label[0] = static_cast<char>(label[0] - 'A' + 'a');
        dl.text(box.x + box.w * 0.5f, box.y + box.h * 0.5f, Align::Centre, TextStyleId::Heading,
                lit ? p.accent : p.text, label);
    }
    dl.fill({kKeysLeft, 438, kKeysW, kHairline}, p.line);
    dl.text(400, 451, Align::Centre, TextStyleId::Label, p.muted, "TOUCH A KEY, OR TURN AND PUSH    BACK: CANCEL");
    dl.text(400, 468, Align::Centre, TextStyleId::Label, p.muted, home.note);
}
} // namespace gui::keyboard
