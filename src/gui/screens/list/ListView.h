// What a list page shows (app/ProjectPage and app/SnapshotsPage fill it, ListScreen draws it): its title, the columns,
// the rows, the row in focus, the first row on screen, what the keys do and what is going on.
#pragma once

#include "gui/render/DrawList.h"

#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace gui::list
{
struct ListColumn
{
    std::string header; // over the column, SNAPSHOT
    float x = 0;        // where its text stands, in lpx: its left edge, centre or right edge as `align` says
    Align align = Align::Left;
    float width = 0; // its cells are cut to fit it, 0 for never
};

struct ListCell
{
    ListCell(std::string t = {}, std::string e = {}) : text(std::move(t)), end(std::move(e)) {}
    ListCell(const char* t) : text(t) {}
    std::string text;
    std::string end; // after the text, kept when that is cut
};

// A question over the list. While it shows, the browse knob picks a choice and its push takes it.
struct ListDialog
{
    std::string title, text;
    std::vector<std::string> choices;
    int focus = 0;
};

struct ListView
{
    std::string title;                       // PROJECT, SNAPSHOTS
    std::vector<ListColumn> columns;         // none: one column, without a header
    std::vector<std::vector<ListCell>> rows; // a cell each column, or a single one over them all: SAVE NEW
    int focus = 0, top = 0;                  // the row in focus, the first row on screen
    int accent = -1; // a row drawn apart when not in focus, -1 for none: SAVE NEW, the snapshot playing
    std::vector<std::string> actions; // what a touch does with the row in focus, a button each under the rows
    std::string hint;                 // what the keys do
    std::string status;               // SAVING 3/8, LOADING 2/5, or why there is no list
    std::optional<ListDialog> dialog;
};
} // namespace gui::list
