// What the LIBRARY page shows (app/LibraryPage.h): the drives with the chosen one's playlists at the left, and the
// tracks of what is chosen there. Only the rows on the screen are filled.
#pragma once

#include <string>
#include <vector>

namespace gui::library
{
struct SideRow
{
    std::string name;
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
    int sideTop = 0, sideCount = 0; // the first on screen, of how many
    std::vector<TrackRow> tracks;
    int top = 0, count = 0;
    int focus = -1;     // of the tracks
    std::string status; // READING, or why there is no list
    std::string total;  // 214 TRACKS
};
} // namespace gui::library
