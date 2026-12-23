// What the on-screen keyboard shows (app/TextEntry.h has the typing).
#pragma once

#include <string>

namespace gui::keyboard
{
struct KeyboardView
{
    std::string title;
    std::string text;
    std::string placeholder; // shown while there is no text: what stands without one
    int focus = 0;           // a key of KeyboardLayout
    bool capitals = false;
};
} // namespace gui::keyboard
