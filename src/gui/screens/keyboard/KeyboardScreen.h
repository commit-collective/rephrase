// The on-screen keyboard: the text being typed over the keys.
#pragma once

#include "gui/core/Widget.h"
#include "gui/render/DrawList.h"
#include "gui/screens/home/HomeView.h"
#include "gui/screens/keyboard/KeyboardView.h"

namespace gui::keyboard
{
class KeyboardScreen
{
public:
    // `home` gives the system's state for the header and the last note.
    void build(DrawList& dl, const KeyboardView& view, const home::HomeView& home, const UiContext& ctx) const;
};
} // namespace gui::keyboard
