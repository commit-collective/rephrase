#include "app/SettingsList.h"

#include "app/TakeName.h"
#include "hal/Audio.h"

#include <algorithm>
#include <charconv>

namespace app
{
namespace
{
using K = SettingDef::Kind;

// AUDIO PERIOD: the periods the device takes (hal/Audio.h)
std::vector<std::string> periodChoices()
{
    std::vector<std::string> out;
    for (const int p : hal::kAudioPeriodChoices)
        out.push_back(std::to_string(p));
    return out;
}

const std::vector<SettingDef>& defs()
{
    static const std::vector<SettingDef> list = {
        {"input_monitor", "INPUT MONITOR", "LINE IN in the headphones. SAMPLING turns it on, performing turns it off",
         K::Choice, "0", false, {"0", "1"}, {"OFF", "ON"}, 0, 0, "", false},
        {"pitch_range", "PITCH RANGE", "How far the PITCH knob moves a take, up and down", K::Number, "12", false, {}, {},
         1, 24, " ST"},
        {"tempo_match", "TEMPO MATCH", "NORMAL plays a take at the master's tempo. HALF/DOUBLE may count it at half or double",
         K::Choice, "normal", false, {"normal", "halfdouble"}, {"NORMAL", "HALF/DOUBLE"}},
        {"take_name", "TAKE NAME", "How a new take is named: {title} {bpm} {len} {n} {deck}", K::Text,
         "{title} {bpm} {n}", false, {"{title} {bpm} {n}", "{title} {n}", "{bpm} {n}", "TAKE {n}"}},
        {"timeline_back", "TIMELINE BACK", "Bars of the past on the timeline", K::Number, "4", false, {}, {}, 1, 16},
        {"timeline_ahead", "TIMELINE AHEAD", "Bars to come on the timeline", K::Number, "4", false, {}, {}, 1, 16},
        {"output2", "OUTPUT 2", "What the DJS-1000's second output plays: MAIN, LINE IN passed through, or as left",
         K::Choice, "master", true, {"master", "thru", "keep"}, {"MASTER", "THRU", "KEEP"}},
        {"midi_map", "MIDI MAPPING", "The MIDI mapping file in the data folder, or none", K::Text, "midi-map.txt", true,
         {"midi-map.txt", "off"}, {"midi-map.txt", "OFF"}},
        {"audio_period", "AUDIO PERIOD", "Frames in each audio period: fewer is quicker, more is safer", K::Choice, "64",
         true, periodChoices()},
        {"audio_periods", "AUDIO PERIODS", "Periods in the audio buffer", K::Number, "2", true, {}, {}, 2, 4},
        {"log_file", "LOG FILE", "Write a log to logs/ in the data folder", K::Choice, "0", true, {"0", "1"},
         {"OFF", "ON"}},
    };
    return list;
}

int toInt(const std::string& s, int fallback)
{
    int v = fallback;
    const auto r = std::from_chars(s.data(), s.data() + s.size(), v);
    return r.ec == std::errc {} ? v : fallback;
}

std::string_view trim(std::string_view s)
{
    while (! s.empty() && (s.front() == ' ' || s.front() == '\t'))
        s.remove_prefix(1);
    while (! s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r'))
        s.remove_suffix(1);
    return s;
}
} // namespace

std::span<const SettingDef> settingDefs() { return defs(); }

const SettingDef* findSetting(std::string_view key) noexcept
{
    for (const auto& d : defs())
        if (key == d.key)
            return &d;
    return nullptr;
}

std::string stepSetting(const SettingDef& def, const std::string& value, int steps)
{
    if (def.kind == K::Number)
        return std::to_string(std::clamp(toInt(value, toInt(def.fallback, def.min)) + steps, def.min, def.max));
    if (def.choices.empty() || steps == 0)
        return value;
    const auto it = std::find(def.choices.begin(), def.choices.end(), value);
    if (it == def.choices.end())
        return steps > 0 ? def.choices.front() : def.choices.back();
    const auto at = std::clamp(static_cast<int>(it - def.choices.begin()) + steps, 0,
                               static_cast<int>(def.choices.size()) - 1);
    return def.choices[static_cast<std::size_t>(at)];
}

std::string settingText(const SettingDef& def, const std::string& value)
{
    if (def.kind == K::Number)
        return value + def.unit;
    for (std::size_t i = 0; i < def.choices.size() && i < def.names.size(); ++i)
        if (def.choices[i] == value)
            return def.names[i];
    if (const auto slash = value.rfind('/'); slash != std::string::npos)
        return value.substr(slash + 1); // a file: its name
    return value;
}

std::string setConfigLine(std::string_view text, std::string_view key, std::string_view value)
{
    // The last line that sets the key: a file read from the top keeps the first one it finds, so all are rewritten
    std::string out;
    bool set = false;
    std::size_t at = 0;
    while (at < text.size())
    {
        std::size_t end = text.find('\n', at);
        const bool last = end == std::string_view::npos;
        if (last)
            end = text.size();
        const std::string_view line = text.substr(at, end - at);
        const std::string_view t = trim(line);
        const auto eq = t.find('=');
        if (! t.empty() && t.front() != '#' && eq != std::string_view::npos && trim(t.substr(0, eq)) == key)
        {
            out.append(key).append("=").append(value);
            set = true;
        }
        else
            out.append(line);
        if (! last)
            out.push_back('\n');
        at = end + 1;
    }
    if (! set)
    {
        if (! out.empty() && out.back() != '\n')
            out.push_back('\n');
        out.append(key).append("=").append(value).push_back('\n');
    }
    return out;
}
} // namespace app
