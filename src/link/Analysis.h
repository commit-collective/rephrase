// A track's waveform and beat grid from rekordbox's analysis files, as a player reads them from the drive. The track's
// row in export.pdb names the .DAT file (link/Library.h). The .EXT file beside it holds the detailed waveforms. The
// layout is the public analysis of the files (Deep Symmetry's): a PMAI header, then tagged sections, all big-endian.
//
//   PQTZ  the beat grid: each beat's place in the bar, the tempo and its time in the track
//   PWAV  the preview: 400 columns over the whole track (in the .DAT)
//   PWV3  the detail: 150 columns a second, one byte each (in the .EXT)
//   PWV5  the colour detail: 150 columns a second, two bytes each (in the .EXT). Only its height is kept
//
// The files come from another device: every length is checked and every size bounded. Plain code, tested on the host
// (tests/analysis_test.cpp).
#pragma once

#include <cstdint>
#include <span>
#include <vector>

namespace prolink
{
struct GridBeat
{
    std::uint32_t timeMs = 0; // in the track
    std::uint16_t bpm100 = 0; // the tempo, hundredths of a BPM
    std::uint8_t barBeat = 0; // 1 to 4
};

// What the analysis files say of a track, as far as Rephrase draws it.
struct TrackWave
{
    std::vector<GridBeat> grid;
    std::vector<std::uint8_t> heights; // 0 to 31, `perSecond` columns a second from the track's start
    double perSecond = 0;              // 150 for the detail. For the preview, 400 over the track's length
    bool detailed = false;
};

inline constexpr std::size_t kMostBeats = 16384;           // over an hour at 200 BPM
inline constexpr std::size_t kMostColumns = 150 * 60 * 40; // 40 minutes of detail
inline constexpr std::size_t kLargestAnalysis = 8u << 20;  // bytes of a file read

// Adds what `file` holds to `wave`: the grid and the preview from a .DAT, the detail from an .EXT. The detail is kept
// over the preview. `durationMs` places the preview (the track's length from export.pdb). False when the file is not
// an analysis file or a section in it does not read.
bool readAnalysis(std::span<const std::uint8_t> file, std::uint32_t durationMs, TrackWave& wave);

// Where a deck is in its track, in ms: the time of its beat `beat` (from 1) in the grid, plus what it played since
// that beat at its pitch. Negative when the grid does not have that beat.
double positionMs(const TrackWave& wave, std::uint32_t beat, double sinceBeatMs, double pitchPercent);

// The loudest column of the waveform from `fromMs` to `toMs` in the track, 0 to 1. 0 outside the track.
float heightBetween(const TrackWave& wave, double fromMs, double toMs);
} // namespace prolink
