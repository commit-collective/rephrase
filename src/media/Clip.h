// A stretch of a track as a take needs it: from a time in the track, at the rate the engine runs at. Plain code,
// tested on the host (tests/media_test.cpp).
#pragma once

#include "base/WaveColumn.h"
#include "media/TrackFile.h"

#include <cstddef>
#include <span>

namespace media
{
// The frame of `file` where the track's own time starts, which its beat grid counts from. It is the first one, except
// in some MP3 files: rekordbox leaves out the encoder's delay for some encoders and not for others. There it is found
// by laying the track's detailed waveform (`columns`, `perSecond` of them a second) over the audio around `aroundMs`.
// 0 when they do not match well enough to tell. Negative when the file does not read.
double findStart(TrackFile& file, std::span<const base::WaveColumn> columns, double perSecond, double aroundMs);

// Fills `stereo` (interleaved) with the audio from the file's frame `from` on, at `rate` frames a second and `gain`.
// Outside the track it is silent. False when the file does not read.
bool cut(TrackFile& file, double from, double rate, float gain, std::span<float> stereo);
} // namespace media
