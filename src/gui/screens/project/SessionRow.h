// A saved session in a list, as PROJECT and the start page show it (app/SessionRows.h fills it).
#pragma once

#include <string>

namespace gui::project
{
struct SessionRow
{
    std::string number; // 0004
    std::string name;   // or its tracks
    std::string end;    // after the name, kept when that is cut: +3
    std::string takes;  // 12 TAKES
    bool named = false; // the name is one it was given
    bool current = false;
};
} // namespace gui::project
