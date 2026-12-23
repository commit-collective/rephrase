// The component contract (v1 ui/widgets/Widget.h, 07-ui-design/components/): a component appends to a DrawList in
// canvas lpx, handles logical control events and reports when it must be redrawn. Components receive plain models
// (props) and callbacks, never feature objects (no ShellApi*, UiState* or EngineFeeds* in a widget); every
// colour, size and duration comes from the theme tokens (UID-050).
#pragma once

#include "gui/core/FitText.h"
#include "gui/render/DrawList.h"
#include "gui/theme/Theme.h"
#include "hal/Controls.h"

#include <string_view>

namespace gui
{

// Focus and two-tap state of the current screen (UID-150…181).
struct FocusState
{
    std::string_view screen{};
    int focused = -1;        // focus ring index, −1 = none
    bool stripBound = false; // first tap bound the knob strip (two-tap model)
};

struct UiContext
{
    const tokens::Palette& palette;
    const TextMeasure& measure;
    double nowMs;
    FocusState& focus;
};

class Widget
{
public:
    virtual ~Widget() = default;
    virtual RectF bounds() const noexcept = 0;
    virtual void build(DrawList&, const UiContext&) const = 0; // append only; no allocation after warm-up
    virtual bool handle(const hal::ControlEvent&, UiContext&) { return false; } // encoder, push, touch
    virtual bool dirty(double nowMs) const
    {
        (void)nowMs;
        return false;
    }
};
} // namespace gui
