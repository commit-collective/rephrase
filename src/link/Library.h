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

namespace prolink
{
struct TrackText
{
    std::string title, artist; // UTF-8, empty when the file has none
    std::string analysis;      // its analysis file on the drive, "/PIONEER/USBANLZ/.../ANLZ0000.DAT" (link/Analysis.h)
    std::uint32_t durationMs = 0;
};

// The title, the artist and the analysis file of the track `id` (its rekordbox id, as a status gives it). Nothing when the file does not
// read or has no such track.
std::optional<TrackText> findTrack(std::span<const std::uint8_t> pdb, std::uint32_t id);

// A DeviceSQL string at `at` in `data`, as UTF-8: short ASCII, long ASCII or long UTF-16LE. Empty when it does not read.
// Cut after about 256 bytes.
std::string deviceString(std::span<const std::uint8_t> data, std::size_t at);
} // namespace prolink
