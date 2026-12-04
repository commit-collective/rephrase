#include "app/Settings.h"

#include "base/os/File.h"

#include <charconv>
#include <filesystem>

namespace app
{
namespace
{
std::string_view trim(std::string_view s) noexcept
{
    while (! s.empty() && (s.front() == ' ' || s.front() == '\t'))
        s.remove_prefix(1);
    while (! s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r'))
        s.remove_suffix(1);
    return s;
}
} // namespace

base::Result<hal::PlatformSettings> parseCommandLine(std::span<const char* const> args)
{
    hal::PlatformSettings s;
    for (const char* a : args)
    {
        std::string_view arg(a);
        if (arg == "--help" || arg == "-h")
        {
            s["help"] = "1";
            continue;
        }
        if (arg.starts_with("--"))
            arg.remove_prefix(2);
        const auto eq = arg.find('=');
        if (eq == std::string_view::npos || eq == 0)
        {
            if (! arg.empty() && a[0] == '-')
            {
                s[std::string(arg)] = "1"; // --flag
                continue;
            }
            return base::Result<hal::PlatformSettings>::failure("Bad argument", std::string(a));
        }
        s[std::string(arg.substr(0, eq))] = std::string(arg.substr(eq + 1));
    }
    return s;
}

void mergeConfigText(std::string_view text, hal::PlatformSettings& out)
{
    while (! text.empty())
    {
        const auto nl = text.find('\n');
        auto line = text.substr(0, nl);
        text = nl == std::string_view::npos ? std::string_view {} : text.substr(nl + 1);
        if (const auto hash = line.find('#'); hash != std::string_view::npos)
            line = line.substr(0, hash);
        const auto eq = line.find('=');
        if (eq == std::string_view::npos)
            continue;
        std::string key(trim(line.substr(0, eq)));
        if (key.empty())
            continue;
        for (char& c : key)
            if (c >= 'A' && c <= 'Z')
                c = static_cast<char>(c - 'A' + 'a');
        out.emplace(std::move(key), std::string(trim(line.substr(eq + 1))));
    }
}

std::string environmentPrefix(std::string_view appId)
{
    std::string out;
    for (const char c : appId)
    {
        const bool alnum = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
        out += c >= 'a' && c <= 'z' ? static_cast<char>(c - 'a' + 'A') : alnum ? c : '_';
    }
    return out + '_';
}

void mergeEnvironment(std::span<const std::pair<std::string, std::string>> vars, std::string_view prefix,
                      hal::PlatformSettings& out)
{
    for (const auto& [name, value] : vars)
    {
        if (name.size() <= prefix.size() || ! name.starts_with(prefix))
            continue;
        std::string key = name.substr(prefix.size());
        for (char& c : key)
            if (c >= 'A' && c <= 'Z')
                c = static_cast<char>(c - 'A' + 'a');
        out.emplace(std::move(key), value);
    }
}

base::Result<void> mergeConfigFile(const std::string& path, hal::PlatformSettings& settings)
{
    std::error_code ec;
    if (! std::filesystem::exists(path, ec))
        return {};
    auto text = base::os::readFile(path, 1 << 20);
    if (! text)
        return text.error();
    const auto& bytes = text.value();
    mergeConfigText(std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size()), settings);
    return {};
}

std::string get(const hal::PlatformSettings& s, const std::string& key, std::string fallback)
{
    const auto it = s.find(key);
    return it == s.end() ? std::move(fallback) : it->second;
}

double getNumber(const hal::PlatformSettings& s, const std::string& key, double fallback)
{
    const auto it = s.find(key);
    if (it == s.end())
        return fallback;
    double v = fallback;
    const auto* b = it->second.data();
    const auto r = std::from_chars(b, b + it->second.size(), v);
    return r.ec == std::errc {} ? v : fallback;
}

const char* usage() noexcept
{
    return "usage: " APP_NAME " [--<key>=<value>] ...\n"
           "  or <PREFIX>_<KEY>=<value> in the environment, or key=value lines in <data>/" APP_NAME ".conf\n"
           "  (the command line wins, then the environment, then the file)\n"
           "\n"
           "  audio=0               no audio\n"
           "  audio_period=<frames> frames a period, 256 by default (64 on DJS-1000)\n"
           "  audio_periods=<n>     periods in the buffer, 3 by default (2 on DJS-1000)\n"
           "  audio_outputs=<n>     output channels to open (default all, 12 on SP-16 or 4 on DJS-1000)\n"
           "  audio_inputs=<n>      input channels to open (default all, 4 on SP-16 or 2 on DJS-1000)\n"
           "  output2=master|thru|keep  DJS-1000: OUTPUT 2 plays MAIN (default), LINE IN passed through,\n"
           "                        or stays as the unit left it (keep)\n"
           "  midi=0                no MIDI ports\n"
           "  midi_map=<file>       the MIDI mapping, <data>/midi-map.txt by default\n"
           "  link=0                not on Pro DJ Link\n"
           "  link_interface=<if>   the network of Pro DJ Link (default eth0)\n"
           "  link_address=<ip>     an address of its own instead, as 127.0.0.46 beside Deckbench's decks\n"
           "  link_broadcast=<ip>   with link_address, its broadcast (default 127.255.255.255 on loopback)\n"
           "  link_number=<7..15>   the first number it announces itself with (default 7)\n"
           "  link_setup=0          only read the interface's address, never set it up\n"
           "  take_length=<beats>   a take's length when the deck has no loop: 1, 2, 4 (default), 8, 16 or 32\n"
           "  take_grid=<beats>     where takes start: 1, 2, 4 (the bar, default), 8 or 16 beats\n"
           "  take_offset_ms=<ms>   where takes are cut, later when positive (default 0)\n"
           "  bench_analysis=<dir>  a folder with ANLZ0000.DAT and .EXT, for decks that serve no drive\n"
           "  take_name=<template>  the takes' names: {title} {bpm} {len} {n} {deck} {id} {drive} (default {title} {bpm} {n})\n"
           "  home_layout=A|B|C     the layout at start, until one is picked (kept in config/layout.conf)\n"
           "  timeline_back=<bars>  the timeline's past, 1 to 16 bars (default 4)\n"
           "  timeline_ahead=<bars> the timeline's future, 1 to 16 bars (default 4)\n"
           "  stat=<seconds>        a STAT line in the log every so often (default 10, 0 = never)\n"
           "  render=soft           the software renderer instead of GLES2\n"
           "  run_seconds=<s>       quit after s seconds (smoke tests)\n"
           "  log_level=debug|info|warn|error\n"
           "  log_file=1            also log to <data>/logs/" APP_NAME ".log\n"
           "  unit=sp16|djs1000     override the detected model (command line or environment)\n"
           "  platform: panel=0, strip=0, brightness=<0..1>, fb_device=<path>, data_dir=<dir>\n";
}
} // namespace app
