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
// The default name, also as a C string for the settings list
inline constexpr char kDefaultTakeNameText[] = "{title} {bpm} {n}";
inline constexpr std::string_view kDefaultTakeName = kDefaultTakeNameText;
inline constexpr std::size_t kLongestTakeName = 96; // bytes, cut on a character

struct TakeFields
{
    std::string_view title;
    double bpm = 0;
    int beats = 0, n = 0, deck = 0, drive = 0;
    std::uint32_t id = 0;
};

std::string takeName(std::string_view pattern, const TakeFields& f);
// The name without the numbers that `pattern` puts after the title: a word for each of its fields there
std::string titleOf(std::string_view name, std::string_view pattern);

// Where a take comes from, kept when its cut begins: the track and deck then, whatever the input follows by the end
struct TakeSource
{
    std::string title; // empty when the track's title is not known
    double tempo = 0;  // the deck's, for a take whose own is not known
    int deck = 0, drive = 0;
    std::uint32_t id = 0;
    bool operator==(const TakeSource&) const = default;
};
// The fields of a take's name: its source as kept, its own tempo when it has one, its beats and its number
inline TakeFields takeFields(const TakeSource& s, double bpm, int beats, int n) noexcept
{
    TakeFields f;
    f.title = s.title;
    f.bpm = bpm > 0 ? bpm : s.tempo;
    f.beats = beats;
    f.n = n;
    f.deck = s.deck;
    f.id = s.id;
    f.drive = s.drive;
    return f;
}
} // namespace app
