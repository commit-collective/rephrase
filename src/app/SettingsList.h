// The settings page's list: each setting's key in rephrase.conf, its name, a line saying what it does, the values it
// takes and when a change takes effect. The page and the file are one set of settings: the page shows what the file
// and the command line say, and writes its changes back to the file under the same keys. Plain code, tested on the
// host (tests/settings_list_test.cpp). A new setting is added to kSettings.
#pragma once

#include "engine/TakeVoice.h"

#include <cstdint>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace app
{
// The page's groups, in its order. The settings of one stand together in the list.
enum class SettingGroup : std::uint8_t
{
    Playing,
    Takes,
    Sound,
    Screen,
    Midi,
    System,
};
const char* settingGroupName(SettingGroup group) noexcept;

struct SettingDef
{
    enum class Kind
    {
        Choice, // one of `choices` (the stored values), shown by `names` when given
        Number, // a whole number from min to max
        Text,   // one of `choices`, or any other value the file holds
    };
    SettingGroup group;
    const char* key;
    const char* label;
    const char* description;
    Kind kind;
    const char* fallback; // the value when the file has none
    bool atStart = false; // taken at the next start, not at once
    std::vector<std::string> choices{};
    std::vector<std::string> names{};
    int min = 0, max = 0;
    const char* unit = ""; // after a number
    bool onPage = true;    // on the settings page. A state the app keeps itself is only in the file
    // Another fallback on some units: the unit's id ("djs1000", "sp16") and its value
    std::vector<std::pair<std::string, std::string>> unitFallbacks{};
};

// The setting's value when the file has none, on the unit `unit` (the `unit` setting)
std::string settingFallback(const SettingDef& def, std::string_view unit);

// Every setting, in the page's order.
std::span<const SettingDef> settingDefs();
const SettingDef* findSetting(std::string_view key) noexcept;

// A setting's value as the app uses it: `given` when the setting takes it, else its fallback on `unit`. A number is
// brought into its range, rounded when written with a decimal part. A text takes any value.
std::string settingValue(const SettingDef& def, const std::string* given, std::string_view unit);
// The listed setting `key` as the app uses it, from `settings`: missing or invalid at its fallback on the unit that
// `settings` names (the `unit` setting)
std::string settingOf(const std::map<std::string, std::string>& settings, std::string_view key);
// The same for a choice, as its place in the setting's list
int settingChoice(std::string_view key, std::string_view value);
// A new take's warp, from WARP, MARKER and SLICE GAP as the settings have them
engine::TakeWarp newTakeWarp(std::string_view warp, std::string_view marker, std::string_view gap);
// The help's lines for the listed settings: key, values, what it does and its fallback
std::string settingsHelp();

// The value `steps` away from `value`: a number moves and stops at its ends, a choice moves along the list and stops
// at its ends. A text value not in its list steps to the list's first (up) or last (down).
std::string stepSetting(const SettingDef& def, const std::string& value, int steps);
// What the page shows for a value.
std::string settingText(const SettingDef& def, const std::string& value);

// One line of a key=value file, as the program reads it: the key in lower case, the value and the comment ('#' to
// the end of the line) trimmed. The key is empty when the line sets none.
struct ConfigLine
{
    std::string key;
    std::string_view value, comment;
};
ConfigLine parseConfigLine(std::string_view line);

// `text` (a key=value file) with `key` set to `value`: its last line for the key is rewritten in place, else a line
// is added at the end. A key matches in any case, as the program reads it. Comments, blank lines and other keys are
// kept as they are.
std::string setConfigLine(std::string_view text, std::string_view key, std::string_view value);
} // namespace app
