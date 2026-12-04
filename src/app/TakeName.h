// A take's name, from a template the DJ sets (`take_name`): the words of their choice, and fields in braces.
//
//   {title}  the input deck's track title, "take" when it has none
//   {bpm}    the tempo the take was cut at, a whole number: 128
//   {len}    its length: 4beat
//   {n}      the takes cut since Rephrase started: 3
//   {deck}   the input deck's number
//   {id}     the track's rekordbox id, 0 when not known
//   {drive}  the player whose drive the track is on, 0 when not known
//
// A brace that names nothing stays as it is. Characters a file name cannot have (/ \ : * ? " < > |) become -, so the
// name can be a file's when takes are saved. Plain code, tested on the host (tests/take_name_test.cpp).
#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace app
{
inline constexpr std::string_view kDefaultTakeName = "{title} {bpm} {n}";
inline constexpr std::size_t kLongestTakeName = 96; // bytes, cut on a character

struct TakeFields
{
    std::string_view title;
    double bpm = 0;
    int beats = 0, n = 0, deck = 0, drive = 0;
    std::uint32_t id = 0;
};

std::string takeName(std::string_view pattern, const TakeFields& f);
} // namespace app
