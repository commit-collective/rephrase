#include "app/SettingsList.h"

#include "app/Params.h"
#include "app/TakeName.h"
#include "hal/Audio.h"

#include <algorithm>
#include <charconv>
#include <cmath>

namespace app
{
namespace
{
using K = SettingDef::Kind;
using G = SettingGroup;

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
        {G::Playing,
         "input_monitor",
         "INPUT MONITOR",
         "LINE IN in the headphones. SAMPLING turns it on, performing turns it off",
         K::Choice,
         "0",
         false,
         {"0", "1"},
         {"OFF", "ON"},
         0,
         0,
         "",
         false},
        {G::Playing,
         "launch_quantize",
         "LAUNCH QUANTIZE",
         "Where pads, snapshots and STOP take effect: the master's next beat, bar, or 2 or 4 bars",
         K::Choice,
         "4",
         false,
         {"1", "4", "8", "16"},
         {"1 BEAT", "1 BAR", "2 BARS", "4 BARS"}},
        {G::Playing,
         "cue_quantize",
         "CUE QUANTIZE",
         "OFF: in CUE, takes start and stop as you press, in time. ON: they wait as they do on MAIN",
         K::Choice,
         "0",
         false,
         {"0", "1"},
         {"OFF", "ON"}},
        {G::Playing,
         "tempo_match",
         "TEMPO MATCH",
         "NORMAL plays a take at the master's tempo. HALF/DOUBLE may count it at half or double",
         K::Choice,
         "normal",
         false,
         {"normal", "halfdouble"},
         {"NORMAL", "HALF/DOUBLE"}},
        {G::Playing,
         "pitch_range",
         "PITCH RANGE",
         "How far the PITCH knob moves a take, up and down",
         K::Number,
         "12",
         false,
         {},
         {},
         1,
         24,
         " ST"},
        {G::Takes,
         "capture",
         "CAPTURE",
         "Where a deck's takes come from: the track on the player (DIRECT), LINE IN, or LINE IN only without a track "
         "(AUTO)",
         K::Choice,
         "auto",
         false,
         {"auto", "linein", "direct"}, // app::Capture
         {"AUTO", "LINE IN", "DIRECT"}},
        {G::Takes,
         "take_name",
         "TAKE NAME",
         "How a new take is named: {title} {bpm} {len} {n} {deck}",
         K::Text,
         kDefaultTakeNameText,
         false,
         {std::string{kDefaultTakeName}, "{title} {n}", "{bpm} {n}", "TAKE {n}"}},
        {G::Takes,
         "warp",
         "WARP",
         "How a new take follows the tempo: REPITCH like a record, SLICE keeps its pitch",
         K::Choice,
         "repitch",
         false,
         {"repitch", "slice"},
         {std::begin(kWarpNames), std::end(kWarpNames)}},
        {G::Takes,
         "warp_marker",
         "MARKER",
         "How long a new take's slices are, on SLICE",
         K::Choice,
         "1/2",
         false,
         {"1/4", "1/2", "1"}, // engine::kMarkerQuarters
         {"1/4 BEAT", "1/2 BEAT", "1 BEAT"}},
        {G::Takes,
         "slice_gap",
         "SLICE GAP",
         "What fills a new take's slices when the tempo is slower, on SLICE",
         K::Choice,
         "silence",
         false,
         {"silence", "loop", "pingpong"},
         {std::begin(kGapNames), std::end(kGapNames)}},
        {G::Takes,
         "stems_ahead",
         "STEMS AHEAD",
         "ON sends each new take to the stems computer, so its stems are ready when you ask",
         K::Choice,
         "0",
         false,
         {"0", "1"},
         {"OFF", "ON"}},
        {G::Sound,
         "output2",
         "OUTPUT 2",
         "What the DJS-1000's second output plays: MAIN, LINE IN passed through, or as left",
         K::Choice,
         "master",
         true,
         {"master", "thru", "keep"},
         {"MASTER", "THRU", "KEEP"}},
        // The DJS-1000 runs its codecs as its own app does, two periods of 64 frames. The SP-16 keeps 256x3.
        {G::Sound,
         "audio_period",
         "AUDIO PERIOD",
         "Frames in each audio period: fewer is quicker, more is safer",
         K::Choice,
         "256",
         true,
         periodChoices(),
         {},
         0,
         0,
         "",
         true,
         {{"djs1000", "64"}}},
        {G::Sound,
         "audio_periods",
         "AUDIO PERIODS",
         "Periods in the audio buffer",
         K::Number,
         "3",
         true,
         {},
         {},
         hal::kMinPeriods,
         hal::kMaxPeriods,
         "",
         true,
         {{"djs1000", "2"}}},
        {G::Screen,
         "waveform",
         "WAVEFORM",
         "How waveforms are coloured: one colour, mixed from lows, mids and highs, or the three apart",
         K::Choice,
         "rgb",
         false,
         {"solid", "rgb", "3band"}, // gui::home::WaveStyle
         {"SOLID", "RGB", "3-BAND"}},
        {G::Screen,
         "selected_take",
         "SELECTED TAKE",
         "ON keeps a row for the selected take on views A and C, even when you do not hear it",
         K::Choice,
         "1",
         false,
         {"0", "1"},
         {"OFF", "ON"}},
        {G::Screen,
         "pad_brightness",
         "PAD BRIGHTNESS",
         "How bright the pads and buttons light: NORMAL, or dimmed for a dark booth",
         K::Choice,
         "normal",
         false,
         {"normal", "dimmed1", "dimmed2", "dimmed3"}, // surface::LampBrightness
         {"NORMAL", "DIM 1", "DIM 2", "DIM 3"}},
        {G::Screen,
         "timeline_back",
         "TIMELINE BACK",
         "Bars of the past on the timeline",
         K::Number,
         "4",
         false,
         {},
         {},
         1,
         16},
        {G::Screen,
         "timeline_ahead",
         "TIMELINE AHEAD",
         "Bars to come on the timeline",
         K::Number,
         "8",
         false,
         {},
         {},
         1,
         16},
        {G::Midi,
         "midi_sync",
         "MIDI SYNC",
         "What DIN sends in time with MAIN: clock, start and stop, or its beats too for a BufferBox",
         K::Choice,
         "off",
         false,
         {"off", "clock", "beats"}, // app::midiSyncMode
         {"OFF", "CLOCK", "+ BEATS"}},
        {G::Midi,
         "sync_source",
         "SYNC SOURCE",
         "What sets the tempo while SYNC is lit: the players' tempo master, or a device's MIDI clock",
         K::Choice,
         "link",
         false,
         {"link", "midi"}, // app::SyncSource
         {"PRO DJ LINK", "MIDI CLOCK"}},
        {G::Midi,
         "midi_map",
         "MIDI MAPPING",
         "The MIDI mapping file in the data folder, or none",
         K::Text,
         "midi-map.txt",
         true,
         {"midi-map.txt", "off"},
         {"midi-map.txt", "OFF"}},
        {G::System,
         "log_file",
         "LOG FILE",
         "Write a log to logs/ in the data folder",
         K::Choice,
         "0",
         true,
         {"0", "1"},
         {"OFF", "ON"}},
    };
    return list;
}

int toInt(const std::string& s, int fallback)
{
    int v = fallback;
    const auto r = std::from_chars(s.data(), s.data() + s.size(), v);
    return r.ec == std::errc{} ? v : fallback;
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

const char* settingGroupName(SettingGroup group) noexcept
{
    constexpr const char* kNames[] = {"PLAYING", "TAKES", "SOUND", "SCREEN", "MIDI", "SYSTEM"};
    return kNames[static_cast<std::size_t>(group)];
}

std::span<const SettingDef> settingDefs()
{
    return defs();
}

const SettingDef* findSetting(std::string_view key) noexcept
{
    for (const auto& d : defs())
        if (key == d.key)
            return &d;
    return nullptr;
}

std::string settingFallback(const SettingDef& def, std::string_view unit)
{
    for (const auto& [id, value] : def.unitFallbacks)
        if (id == unit)
            return value;
    return def.fallback;
}

std::string settingValue(const SettingDef& def, const std::string* given, std::string_view unit)
{
    if (given == nullptr)
        return settingFallback(def, unit);
    switch (def.kind)
    {
    case K::Number:
    {
        double v = 0;
        const auto r = std::from_chars(given->data(), given->data() + given->size(), v);
        if (r.ec != std::errc{} || r.ptr != given->data() + given->size() || ! std::isfinite(v))
            return settingFallback(def, unit);
        return std::to_string(std::clamp(static_cast<int>(std::lround(std::clamp(v, -1e9, 1e9))), def.min, def.max));
    }
    case K::Choice:
    {
        if (std::find(def.choices.begin(), def.choices.end(), *given) != def.choices.end())
            return *given;
        // A number written another way, 128.0 for 128, as a number setting reads it
        double v = 0;
        const auto r = std::from_chars(given->data(), given->data() + given->size(), v);
        if (r.ec == std::errc{} && r.ptr == given->data() + given->size() && std::isfinite(v))
        {
            const auto n = std::to_string(std::lround(std::clamp(v, -1e9, 1e9)));
            if (std::find(def.choices.begin(), def.choices.end(), n) != def.choices.end())
                return n;
        }
        return settingFallback(def, unit);
    }
    case K::Text:
        return *given;
    }
    return settingFallback(def, unit);
}

std::string settingOf(const std::map<std::string, std::string>& settings, std::string_view key)
{
    const auto* d = findSetting(key);
    if (d == nullptr)
        return {};
    const auto it = settings.find(d->key);
    const auto unit = settings.find("unit");
    return settingValue(*d, it != settings.end() ? &it->second : nullptr,
                        unit != settings.end() ? std::string_view(unit->second) : std::string_view{});
}

int settingChoice(std::string_view key, std::string_view value)
{
    const auto* d = findSetting(key);
    if (d == nullptr)
        return 0;
    const auto at = std::find(d->choices.begin(), d->choices.end(), value);
    const auto fallback = std::find(d->choices.begin(), d->choices.end(), d->fallback);
    return static_cast<int>((at != d->choices.end() ? at : fallback) - d->choices.begin());
}

engine::TakeWarp newTakeWarp(std::string_view warp, std::string_view marker, std::string_view gap)
{
    engine::TakeWarp w;
    w.mode = static_cast<engine::Warp>(settingChoice("warp", warp));
    w.markerQuarters = engine::kMarkerQuarters[static_cast<std::size_t>(settingChoice("warp_marker", marker))];
    w.gap = static_cast<engine::SliceGap>(settingChoice("slice_gap", gap));
    return w;
}

std::string settingsHelp()
{
    std::string out;
    for (const auto& d : defs())
    {
        std::string values;
        if (d.kind == K::Number)
            values = std::to_string(d.min) + ".." + std::to_string(d.max);
        else
            for (const auto& c : d.choices)
                values += (values.empty() ? "" : "|") + c;
        std::string fallback = d.fallback;
        for (const auto& [unit, value] : d.unitFallbacks)
            fallback.append(", ").append(value).append(" on ").append(unit);
        out.append("  ").append(d.key).append("=").append(values).append("\n      ");
        out.append(d.description).append(" (default ").append(fallback).append(")\n");
    }
    return out;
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
    const auto at =
        std::clamp(static_cast<int>(it - def.choices.begin()) + steps, 0, static_cast<int>(def.choices.size()) - 1);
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

ConfigLine parseConfigLine(std::string_view line)
{
    ConfigLine out;
    if (const auto hash = line.find('#'); hash != std::string_view::npos)
    {
        out.comment = trim(line.substr(hash));
        line = line.substr(0, hash);
    }
    const auto eq = line.find('=');
    if (eq == std::string_view::npos)
        return out;
    for (const char c : trim(line.substr(0, eq)))
        out.key += c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
    out.value = trim(line.substr(eq + 1));
    return out;
}

std::string setConfigLine(std::string_view text, std::string_view key, std::string_view value)
{
    // The last line that sets the key: a file read from the top keeps the first one it finds, so all are rewritten
    const std::string wanted = parseConfigLine(std::string(key) + "=").key;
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
        const ConfigLine parsed = parseConfigLine(line);
        if (! parsed.key.empty() && parsed.key == wanted)
        {
            out.append(key).append("=").append(value);
            if (! parsed.comment.empty())
                out.append(" ").append(parsed.comment);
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
