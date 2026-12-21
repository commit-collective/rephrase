// What the PROJECT page shows (app/ProjectPage fills it, ProjectScreen draws it): SAVE NEW, then the saved sessions,
// newest first, the row in focus, the first row on screen and what is going on.
#pragma once

#include <string>
#include <vector>

namespace gui::project
{
struct ProjectView
{
    std::vector<std::string> rows; // SAVE NEW, then SESSION 0004 and on
    int focus = 0, top = 0;        // the row in focus, the first row on screen
    std::string status;            // SAVING 3/8, LOADING 2/5, or why there is no list
};
} // namespace gui::project
