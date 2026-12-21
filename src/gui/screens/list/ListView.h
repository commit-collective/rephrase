// What a list page shows (app/ProjectPage and app/ScenePage fill it, ListScreen draws it): its title, the rows, the
// row in focus, the first row on screen, what the keys do and what is going on.
#pragma once

#include <string>
#include <vector>

namespace gui::list
{
struct ListView
{
    std::string title;             // PROJECT, SCENE
    std::vector<std::string> rows; // SAVE NEW, then SESSION 0004 and on
    int focus = 0, top = 0;        // the row in focus, the first row on screen
    int accent = -1;               // a row drawn apart when not in focus, -1 for none: SAVE NEW, the snapshot playing
    std::string hint;              // what the keys do
    std::string status;            // SAVING 3/8, LOADING 2/5, or why there is no list
};
} // namespace gui::list
