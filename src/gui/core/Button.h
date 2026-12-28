// A large button with a word in it, on every page that has some: filled, or an outline, and muted while it would do
// nothing.
#pragma once

#include "gui/core/Control.h"
#include "gui/render/DrawList.h"
#include "gui/theme/Theme.h"

#include <cstdint>
#include <string_view>

namespace gui
{
struct ButtonLook
{
    std::uint32_t fill = 0;   // 0 for an outline
    std::uint32_t colour = 0; // of the word on an outline, 0 for the text's own
    bool there = true;        // it does something now
    bool focus = false;       // the browse knob is on it
};

inline void button(DrawList& dl, const tokens::Palette& p, const RectF& r, std::string_view name,
                   const ButtonLook& look = {}, float dy = 0)
{
    const bool filled = look.fill != 0 && look.there;
    if (filled)
        controlFill(dl, r, look.fill);
    if (look.focus || ! filled)
        controlFrame(dl, r,
                     look.focus   ? p.accent
                     : look.there ? p.lineStrong
                                  : p.line,
                     static_cast<float>(look.focus ? tokens::borderFocus : tokens::borderHairline));
    dl.text(r.x + r.w * 0.5f, r.y + r.h * 0.5f + dy, Align::Centre, TextStyleId::Heading,
            filled             ? p.bg
            : ! look.there     ? p.muted
            : look.colour != 0 ? look.colour
                               : p.text,
            name);
}
} // namespace gui
