// A track's title and artist from rekordbox's database file, PIONEER/rekordbox/export.pdb, held whole in memory. The
// layout is the public analysis of the file (Deep Symmetry's): pages of a size given in the header, page 0 the header
// with a pointer to each table's list of pages, the rows of a data page from byte 0x28 and their offsets backwards
// from the page's end, in groups of 16. The file comes from another device: every read is checked against its size.
// Plain code, tested on the host (tests/titles_test.cpp).
#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace prolink
{
struct TrackText
{
    std::string title, artist; // UTF-8, empty when the file has none
    std::string analysis;      // its analysis file on the drive, "/PIONEER/USBANLZ/.../ANLZ0000.DAT" (link/Analysis.h)
    std::string file;          // the track itself on the drive, "/Contents/.../name.mp3"
    std::uint32_t durationMs = 0;
};

// The title, the artist and the files of the track `id` (its rekordbox id, as a status gives it). Nothing when
// the file does not read or has no such track.
std::optional<TrackText> findTrack(std::span<const std::uint8_t> pdb, std::uint32_t id);

// What a list of tracks shows of one.
struct ListedTrack
{
    std::uint32_t id = 0;
    std::string title, artist; // the file's name when it has no title
    double bpm = 0;
    std::uint32_t durationMs = 0;
};

// A playlist or a folder of them, in the order of the tree. The tracks are places in Listing::tracks.
struct ListedPlaylist
{
    std::string name;
    int depth = 0;
    bool folder = false;
    std::vector<std::uint32_t> tracks;
};

// Every track of a drive by its title, and its playlists.
struct Listing
{
    std::vector<ListedTrack> tracks;
    std::vector<ListedPlaylist> playlists;
};
Listing listTracks(std::span<const std::uint8_t> pdb);

// A DeviceSQL string at `at` in `data`, as UTF-8: short ASCII, long ASCII or long UTF-16LE. Empty when it does not
// read. Cut after about `longest`
// bytes, as a broken file can claim far more.
inline constexpr std::size_t kLongestText = 256, kLongestPath = 2048;
std::string deviceString(std::span<const std::uint8_t> data, std::size_t at, std::size_t longest = kLongestText);
} // namespace prolink
