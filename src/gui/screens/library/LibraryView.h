// What the LIBRARY page shows (app/LibraryPage.h): the drives with the open one's playlists at the left, and the
// tracks of what is chosen there. Only the rows on the screen are filled.
#pragma once

#include <string>
#include <vector>

namespace gui::library
{
struct SideRow
{
    enum class Mark
    {
        None,
        Closed, // a drive or a folder to open
        Open,
    };
    std::string name, count; // and how many tracks
    Mark mark = Mark::None;
    int indent = 0;      // of a playlist in its folder
    bool drive = false;  // else a playlist or a folder of the drive above
    bool chosen = false; // its tracks are at the right
};

struct TrackRow
{
    std::string title, artist, bpm, length;
    bool loaded = false; // on INPUT
};

struct LibraryView
{
    std::vector<SideRow> side;
    std::vector<std::string> path;  // the drive and the folders that lead to the chosen row, and its name
    int sideTop = 0, sideCount = 0; // the first on screen, of how many
    std::vector<TrackRow> tracks;
    int top = 0, count = 0;
    int focus = -1;        // of the tracks
    bool inTracks = false; // the browse knob is on them, else on the rows at the left
    double sinceMs = 0;    // when the browse knob came to its row, whose name scrolls from then
    std::string hint;      // in the tracks' place, when there are none
    std::string status;    // READING, or why there is no list
    std::string total;     // 214 TRACKS
};
} // namespace gui::library
