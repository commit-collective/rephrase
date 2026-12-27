// dr_mp3 and dr_flac (third_party/dr_libs) with this program's options: samples as float, and no files of their own.
#pragma once

#define DR_MP3_FLOAT_OUTPUT
#define DR_MP3_NO_STDIO
#define DR_FLAC_NO_STDIO
#define DR_FLAC_NO_OGG

// IWYU pragma: begin_exports
#include <dr_flac.h>
#include <dr_mp3.h>
// IWYU pragma: end_exports
