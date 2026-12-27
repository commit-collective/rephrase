// A track's waveform and beat grid from rekordbox's analysis files, as a player reads them from the drive. The track's
// row in export.pdb names the .DAT file (link/Library.h). The .EXT file beside it holds the detailed waveforms. The
// layout is the public analysis of the files (Deep Symmetry's): a PMAI header, then tagged sections, all big-endian.
//
//   PQTZ  the beat grid: each beat's place in the bar, the tempo and its time in the track
//   PWAV  the preview: 400 columns over the whole track (in the .DAT)
//   PWV3  the detail: 150 columns a second, one byte each (in the .EXT)
//   PWV5  the colour detail: 150 columns a second, two bytes each (in the .EXT): red, green, blue and height
//
// The files come from another device: every length is checked and every size bounded. Plain code, tested on the host
// (tests/analysis_test.cpp).
#pragma once

#include "base/WaveColumn.h"

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace prolink
{
struct GridBeat
{
    std::uint32_t timeMs = 0; // in the track
    std::uint16_t bpm100 = 0; // the tempo, hundredths of a BPM
    std::uint8_t barBeat = 0; // 1 to 4
};

// What the drive says of a track, as far as Rephrase uses it: its analysis files, and where the track itself is.
struct TrackWave
{
    std::vector<GridBeat> grid;
    // `perSecond` columns a second from the track's start. Only the colour detail has the bands: rekordbox draws the
    // low part red, the middle green and the high blue
    std::vector<base::WaveColumn> columns;
    double perSecond = 0; // 150 for the detail. For the preview, 400 over the track's length
    bool detailed = false;
    std::string file;   // the track on the drive (link/Library.h), empty when not known
    bool local = false; // the bench's: `file` is a path on this machine
};

inline constexpr std::size_t kMostBeats = 16384;           // over an hour at 200 BPM
inline constexpr std::size_t kMostColumns = 150 * 60 * 40; // 40 minutes of detail
inline constexpr std::size_t kLargestAnalysis = 8u << 20;  // bytes of a file read

// Adds what `file` holds to `wave`: the grid and the preview from a .DAT, the detail from an .EXT. The detail is kept
// over the preview, and the colour detail over the plain one. `durationMs` places the preview (the track's length from
// export.pdb). False when the file is not an analysis file or a section in it does not read.
bool readAnalysis(std::span<const std::uint8_t> file, std::uint32_t durationMs, TrackWave& wave);

// Where a deck is in its track, in ms: the time of its beat `beat` (from 1) in the grid, plus what it played since
// that beat at its pitch. Negative when the grid does not have that beat.
double positionMs(const TrackWave& wave, std::uint32_t beat, double sinceBeatMs, double pitchPercent);
} // namespace prolink
