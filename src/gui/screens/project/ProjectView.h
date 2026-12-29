// What the PROJECT page shows (app/ProjectPage fills it, ProjectScreen draws it): the three ways to save or start over,
// the sessions on the stick, and what is done with the one in focus.
#pragma once

#include "gui/screens/dialog/Dialog.h"
#include "gui/screens/project/SessionRow.h"

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace gui::project
{
// The buttons: those at the left, then those under the sessions
enum class Key : std::uint8_t
{
    New,
    SaveNew,
    SaveOver,
    Load,
    Rename,
    Delete,
    None,
};
inline constexpr int kKeys = 6;

struct ProjectView
{
    std::vector<SessionRow> sessions;
    int focus = -1, top = 0;          // the session in focus, -1 when a button at the left is, and the first on screen
    Key key = Key::None;              // the button at the left in focus
    std::array<bool, kKeys> there;    // the buttons that do something now
    std::array<std::string, 3> under; // under the names of those at the left: AS SESSION 0015
    std::string count;                // 14 SESSIONS ON THE STICK
    std::string status;               // SAVING 3/8, LOADING 2/5, or why there is no list
    bool unsaved = false;             // something changed since the last save or load
    std::optional<dialog::DialogView> dialog;
};
} // namespace gui::project
