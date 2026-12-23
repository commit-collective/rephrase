#include "app/SessionFile.h"

#include "app/FileWriter.h"
#include "app/FxKnobs.h"
#include "app/History.h"
#include "app/SettingsList.h"
#include "app/StemAudio.h"
#include "engine/BeatGrid.h"
#include "engine/Scheduler.h"

#include <algorithm>
#include <array>
#include <bit>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <system_error>

namespace app
{
namespace
{
constexpr std::string_view kNameKey = "name";

static_assert(std::endian::native == std::endian::little, "WAV files are little-endian, as the unit and the host are");

// A value as one line keeps it: '%', '#' (a comment), control characters and spaces at either end as %XX
std::string encode(std::string_view v)
{
    std::string out;
    for (std::size_t i = 0; i < v.size(); ++i)
    {
        const auto c = static_cast<unsigned char>(v[i]);
        const bool edge = c == ' ' && (i == 0 || i + 1 == v.size());
        if (c == '%' || c == '#' || c < 0x20 || c == 0x7f || edge)
        {
            char hex[4];
            std::snprintf(hex, sizeof hex, "%%%02X", c);
            out += hex;
        }
        else
            out += static_cast<char>(c);
    }
    return out;
}

std::string decode(std::string_view v)
{
    std::string out;
    for (std::size_t i = 0; i < v.size(); ++i)
    {
        unsigned value = 0;
        if (v[i] == '%' && i + 2 < v.size() &&
            std::from_chars(v.data() + i + 1, v.data() + i + 3, value, 16).ptr == v.data() + i + 3)
        {
            out += static_cast<char>(value);
            i += 2;
        }
        else
            out += v[i];
    }
    return out;
}

std::string number(double v)
{
    char buf[32];
    const auto r = std::to_chars(buf, buf + sizeof buf, v);
    return {buf, r.ptr};
}

template <typename T> bool parse(std::string_view s, T& out)
{
    const auto r = std::from_chars(s.data(), s.data() + s.size(), out);
    return r.ec == std::errc{} && r.ptr == s.data() + s.size();
}

// A choice kept as its number, up to `last`
template <typename E> bool parseChoice(std::string_view s, E last, E& out)
{
    int v = 0;
    if (! parse(s, v) || v < 0 || v > static_cast<int>(last))
        return false;
    out = static_cast<E>(v);
    return true;
}

void put(std::string& out, std::string_view prefix, int pad, const char* field, std::string_view value)
{
    out += prefix;
    out += "pad.";
    out += std::to_string(pad + 1);
    out += '.';
    out += field;
    out += '=';
    out += value;
    out += '\n';
}

// A take's groove: its rows' picks, then DISTURB. A line that does not read is no groove.
std::string grooveLine(const engine::Groove& g)
{
    std::string line;
    for (const auto p : g.pick)
        line += std::to_string(p) + " ";
    return line + std::to_string(g.disturb);
}
engine::Groove grooveOfLine(std::string_view line)
{
    engine::Groove g;
    for (std::size_t i = 0; i <= g.pick.size(); ++i)
    {
        const std::size_t end = std::min(line.find(' '), line.size());
        const bool pick = i < g.pick.size();
        int v = 0;
        if (! parse(line.substr(0, end), v) || v < 0 || v > (pick ? engine::kGroovePicks : engine::kDisturbMax))
            return {};
        (pick ? g.pick[i] : g.disturb) = static_cast<std::uint8_t>(v);
        line.remove_prefix(std::min(end + 1, line.size()));
    }
    return line.empty() ? g : engine::Groove{};
}

// A field of a pad, from its key's part after "pad.<n>.". One that does not read keeps its default.
void setField(SavedPad& p, std::string_view field, std::string_view value)
{
    auto& c = p.controls;
    if (field == "file")
        p.file = decode(value);
    else if (field == "name")
        p.name = decode(value);
    else if (field == "title")
        p.source.title = decode(value);
    else if (field == "tempo")
        (void)parse(value, p.source.tempo);
    else if (field == "deck")
        (void)parse(value, p.source.deck);
    else if (field == "drive")
        (void)parse(value, p.source.drive);
    else if (field == "track")
        (void)parse(value, p.source.id);
    else if (field == "beats")
        (void)parse(value, p.cutBeats);
    else if (field == "frames_per_beat")
        (void)parse(value, p.cutFramesPerBeat);
    else if (field == "count_beats")
        (void)parse(value, p.countBeats);
    else if (field == "level")
        (void)parse(value, c.level10);
    else if (field == "pitch")
        (void)parse(value, c.cents);
    else if (field == "filter")
        (void)parse(value, c.filter);
    else if (field == "start")
        (void)parse(value, c.start16);
    else if (field == "length")
        (void)parse(value, c.lengthQuarters);
    else if (field == "position")
        (void)parse(value, c.position);
    else if (field == "warp")
        (void)parseChoice(value, engine::Warp::Slice, c.warp.mode);
    else if (field == "marker")
        (void)parse(value, c.warp.markerQuarters);
    else if (field == "slice_gap")
        (void)parseChoice(value, engine::SliceGap::PingPong, c.warp.gap);
    else if (field == "groove")
        c.groove = grooveOfLine(value);
    else if (field == "stems") // only a split take has it
    {
        p.split = true;
        int on = 0;
        if (parse(value, on) && on >= 0 && on <= engine::kAllStems)
            c.stems = static_cast<engine::StemMask>(on);
    }
    else if (field.size() == 3 && field.substr(0, 2) == "fx" && field[2] >= '1' && field[2] < '1' + engine::kChainSlots)
        c.fx[static_cast<std::size_t>(field[2] - '1')] = fxOfLine(value, false);
}

// What a pad must hold to be a take: its file, and the beats in it
bool usable(const SavedPad& p)
{
    return ! p.file.empty() && p.file.find_first_of("/\\") == std::string::npos && p.cutBeats > 0 &&
           p.cutBeats <= engine::kLongestTake && std::isfinite(p.cutFramesPerBeat) && p.cutFramesPerBeat > 0;
}

// A setting out of its range is damaged: it goes to its default, and the take stays with the others
void repair(SavedPad& p)
{
    const engine::TakeControls rest;
    auto& c = p.controls;
    const auto within = [](int& v, int low, int high, int otherwise)
    {
        if (v < low || v > high)
            v = otherwise;
    };
    within(p.countBeats, 0, 4 * engine::kLongestTake, 0);
    within(c.level10, engine::TakeControls::kLevelOff, engine::kLevelMax10, rest.level10);
    within(c.cents, -engine::kCentsMax, engine::kCentsMax, rest.cents);
    within(c.filter, -engine::kFilterSteps, engine::kFilterSteps, rest.filter);
    within(c.position, -engine::kPositionMax, engine::kPositionMax, rest.position);
    within(c.start16, 0, 16 * 4 * engine::kLongestTake, rest.start16);
    within(c.lengthQuarters, 0, 4 * 4 * engine::kLongestTake, rest.lengthQuarters);
    if (! engine::isMarker(c.warp.markerQuarters))
        c.warp.markerQuarters = rest.warp.markerQuarters;
}

void put16(std::string& out, std::uint16_t v)
{
    out.append(reinterpret_cast<const char*>(&v), 2);
}
void put32(std::string& out, std::uint32_t v)
{
    out.append(reinterpret_cast<const char*>(&v), 4);
}
std::uint32_t get32(const std::byte* p)
{
    std::uint32_t v;
    std::memcpy(&v, p, 4);
    return v;
}
std::uint16_t get16(const std::byte* p)
{
    std::uint16_t v;
    std::memcpy(&v, p, 2);
    return v;
}
// A pad's lines, each key after `prefix`
void putPad(std::string& out, std::string_view prefix, const SavedPad& p)
{
    const auto& c = p.controls;
    const int i = p.pad;
    put(out, prefix, i, "file", encode(p.file));
    put(out, prefix, i, "name", encode(p.name));
    put(out, prefix, i, "title", encode(p.source.title));
    put(out, prefix, i, "tempo", number(p.source.tempo));
    put(out, prefix, i, "deck", std::to_string(p.source.deck));
    put(out, prefix, i, "drive", std::to_string(p.source.drive));
    put(out, prefix, i, "track", std::to_string(p.source.id));
    put(out, prefix, i, "beats", std::to_string(p.cutBeats));
    put(out, prefix, i, "frames_per_beat", number(p.cutFramesPerBeat));
    put(out, prefix, i, "count_beats", std::to_string(p.countBeats));
    put(out, prefix, i, "level", std::to_string(c.level10));
    put(out, prefix, i, "pitch", std::to_string(c.cents));
    put(out, prefix, i, "filter", std::to_string(c.filter));
    put(out, prefix, i, "start", std::to_string(c.start16));
    put(out, prefix, i, "length", std::to_string(c.lengthQuarters));
    put(out, prefix, i, "position", std::to_string(c.position));
    put(out, prefix, i, "warp", std::to_string(static_cast<int>(c.warp.mode)));
    put(out, prefix, i, "marker", std::to_string(c.warp.markerQuarters));
    put(out, prefix, i, "slice_gap", std::to_string(static_cast<int>(c.warp.gap)));
    if (c.groove != engine::Groove{})
        put(out, prefix, i, "groove", grooveLine(c.groove));
    if (p.split)
        put(out, prefix, i, "stems", std::to_string(c.stems));
    for (std::size_t k = 0; k < c.fx.size(); ++k)
        if (c.fx[k].type != engine::FxType::None)
            put(out, prefix, i, ("fx" + std::to_string(k + 1)).c_str(), fxLine(c.fx[k]));
}

// The pads read so far, of the session or of one snapshot
struct PadsRead
{
    std::array<SavedPad, engine::kTakes> pads{};
    std::array<bool, engine::kTakes> seen{};

    // A line whose key, after its prefix, is pad.<n>.<field>. False when it is not a pad's.
    bool line(std::string_view key, std::string_view value)
    {
        if (key.substr(0, 4) != "pad.")
            return false;
        key.remove_prefix(4);
        const auto dot = key.find('.');
        int n = 0;
        if (dot == std::string_view::npos || ! parse(key.substr(0, dot), n) || n < 1 || n > engine::kTakes)
            return false;
        const auto i = static_cast<std::size_t>(n - 1);
        seen[i] = true;
        pads[i].pad = n - 1;
        setField(pads[i], key.substr(dot + 1), value);
        return true;
    }
    // `whole` is cleared when one is left out
    std::vector<SavedPad> usablePads(bool& whole) const
    {
        std::vector<SavedPad> out;
        for (std::size_t i = 0; i < pads.size(); ++i)
            if (seen[i] && usable(pads[i]))
            {
                out.push_back(pads[i]);
                repair(out.back());
            }
            else if (seen[i])
                whole = false;
        return out;
    }
};

std::string lowered(std::string_view name)
{
    std::string s(name);
    std::transform(s.begin(), s.end(), s.begin(),
                   [](char ch) { return ch >= 'A' && ch <= 'Z' ? static_cast<char>(ch - 'A' + 'a') : ch; });
    return s;
}

bool tag(const std::byte* p, const char* t)
{
    return std::memcmp(p, t, 4) == 0;
}

constexpr std::uint16_t kIeeeFloat = 3;
constexpr std::uint16_t kChannels = 2;
constexpr std::string_view kWav = ".wav";
} // namespace

std::string takeFileName(int pad)
{
    char buf[32];
    std::snprintf(buf, sizeof buf, "take%02d.wav", pad + 1);
    return buf;
}

std::string snapshotFileName(int snapshot, int pad)
{
    char buf[48]; // room for any two ints
    std::snprintf(buf, sizeof buf, "snap%02d-take%02d.wav", snapshot + 1, pad + 1);
    return buf;
}

std::string stemFileName(const std::string& file, int stem)
{
    const std::string_view base(file.data(), file.size() - (file.ends_with(kWav) ? kWav.size() : 0));
    return std::string(base) + "-" + std::string(kStemNames.at(static_cast<std::size_t>(stem))) + std::string(kWav);
}

std::string versionedFileName(const std::string& name, int version)
{
    return version <= 1 ? name : "v" + std::to_string(version) + "-" + name;
}

int takeFileVersion(std::string_view name)
{
    std::string s = lowered(name);
    int version = 1;
    if (int read = 0, at = 0; std::sscanf(s.c_str(), "v%6d-%n", &read, &at) == 1 && at > 0 && read > 1)
    {
        version = read;
        s.erase(0, static_cast<std::size_t>(at));
    }
    if (constexpr std::string_view left = kNewSuffix; s.ends_with(left))
        s.resize(s.size() - left.size());
    for (const auto stem : kStemNames) // a stem's is its take's
        if (const std::string end = "-" + std::string(stem) + std::string(kWav); s.ends_with(end))
        {
            s.replace(s.size() - end.size(), end.size(), kWav);
            break;
        }
    for (int pad = 0; pad < engine::kTakes; ++pad)
    {
        if (s == takeFileName(pad))
            return version;
        for (int snapshot = 0; snapshot < kSnapshots; ++snapshot)
            if (s == snapshotFileName(snapshot, pad))
                return version;
    }
    return 0;
}

bool isSessionText(std::string_view name)
{
    return lowered(name) == kSessionText;
}

std::string sessionFolderName(int number)
{
    char buf[32];
    std::snprintf(buf, sizeof buf, "%0*d", kSessionDigits, number);
    return buf;
}

int sessionNumber(std::string_view folder)
{
    int n = 0;
    return folder.size() == kSessionDigits && parse(folder, n) && n > 0 ? n : 0;
}

std::string sessionText(const std::vector<SavedPad>& pads, const std::vector<SavedSnapshot>& snapshots,
                        std::string_view name)
{
    std::string out =
        "# A Rephrase session: each pad's take and its settings\nformat=" + std::to_string(kSessionFormat) + "\n";
    out.append(kNameKey).append("=").append(encode(name)).append("\n");
    for (const auto& p : pads)
        putPad(out, "", p);
    for (const auto& s : snapshots)
    {
        const std::string prefix = "snapshot." + std::to_string(s.index + 1) + ".";
        out += prefix + "main=" + std::to_string(s.main) + "\n";
        for (const auto& p : s.pads)
            putPad(out, prefix, p);
    }
    return out;
}

SavedSession parseSession(std::string_view text)
{
    SavedSession out;
    PadsRead pads;
    std::array<PadsRead, kSnapshots> snaps{};
    std::array<bool, kSnapshots> stored{}, named{};
    std::array<std::uint32_t, kSnapshots> main{};
    std::size_t at = 0;
    while (at < text.size())
    {
        auto end = text.find('\n', at);
        if (end == std::string_view::npos)
            end = text.size();
        const auto line = parseConfigLine(text.substr(at, end - at));
        at = end + 1;
        std::string_view key = line.key;
        if (key == "format")
            parse(line.value, out.format);
        else if (key == kNameKey)
            out.name = decode(line.value);
        else if (key.substr(0, 9) == "snapshot.")
        {
            key.remove_prefix(9);
            const auto dot = key.find('.');
            int n = 0;
            if (dot == std::string_view::npos || ! parse(key.substr(0, dot), n) || n < 1 || n > kSnapshots)
                continue;
            const auto i = static_cast<std::size_t>(n - 1);
            key.remove_prefix(dot + 1);
            named[i] = true;
            if (key == "main")
                stored[i] = parse(line.value, main[i]);
            else
                snaps[i].line(key, line.value);
        }
        else
            pads.line(key, line.value);
    }
    if (out.format < 1)
        return {};
    out.pads = pads.usablePads(out.whole);
    for (std::size_t i = 0; i < snaps.size(); ++i)
        if (stored[i])
            out.snapshots.push_back({static_cast<int>(i), main[i], snaps[i].usablePads(out.whole)});
        else if (named[i])
            out.whole = false;
    return out;
}

std::string renamedSession(std::string_view text, std::string_view name)
{
    return setConfigLine(text, kNameKey, encode(name));
}

SessionInfo sessionInfo(std::string name, const std::vector<SavedPad>& pads)
{
    SessionInfo out{std::move(name), {}, static_cast<int>(pads.size())};
    for (const auto& p : pads)
        if (const auto& title = p.source.title.empty() ? p.name : p.source.title;
            ! title.empty() && std::find(out.titles.begin(), out.titles.end(), title) == out.titles.end())
            out.titles.push_back(title);
    return out;
}

SessionInfo describeSession(std::string_view text)
{
    std::string kept; // most of a full session is its snapshots' lines
    for (std::size_t at = 0; at < text.size();)
    {
        const auto end = std::min(text.find('\n', at), text.size());
        if (const auto line = text.substr(at, end - at); line.substr(0, 9) != "snapshot.")
            kept.append(line).append("\n");
        at = end + 1;
    }
    auto s = parseSession(kept);
    return sessionInfo(std::move(s.name), s.pads);
}

std::string wavBytes(const float* interleaved, std::uint32_t frames, std::uint32_t rate)
{
    const std::uint32_t data = frames * kChannels * 4;
    std::string out;
    out.reserve(44 + data);
    out += "RIFF";
    put32(out, 36 + data);
    out += "WAVEfmt ";
    put32(out, 16);
    put16(out, kIeeeFloat);
    put16(out, kChannels);
    put32(out, rate);
    put32(out, rate * kChannels * 4);
    put16(out, kChannels * 4);
    put16(out, 32);
    out += "data";
    put32(out, data);
    out.append(reinterpret_cast<const char*>(interleaved), data);
    return out;
}

std::span<const std::byte> wavSamples(std::span<const std::byte> bytes, std::uint32_t& rate)
{
    const auto* p = bytes.data();
    if (bytes.size() < 12 || ! tag(p, "RIFF") || ! tag(p + 8, "WAVE"))
        return {};
    bool format = false;
    for (std::size_t at = 12; at + 8 <= bytes.size();)
    {
        const std::uint32_t size = get32(p + at + 4);
        const std::size_t body = at + 8;
        if (size > bytes.size() - body)
            return {};
        if (tag(p + at, "fmt "))
        {
            if (size < 16 || get16(p + body) != kIeeeFloat || get16(p + body + 2) != kChannels ||
                get16(p + body + 14) != 32)
                return {};
            rate = get32(p + body + 4);
            format = rate > 0;
        }
        else if (tag(p + at, "data"))
        {
            if (! format || size % (kChannels * 4) != 0)
                return {};
            return bytes.subspan(body, size);
        }
        at = body + size + (size & 1);
    }
    return {};
}

bool readWav(std::span<const std::byte> bytes, std::vector<float>& interleaved, std::uint32_t& rate)
{
    const auto samples = wavSamples(bytes, rate);
    if (samples.empty())
        return false;
    interleaved.resize(samples.size() / sizeof(float));
    std::memcpy(interleaved.data(), samples.data(), samples.size());
    return true;
}
} // namespace app
