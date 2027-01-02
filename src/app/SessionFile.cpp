#include "app/SessionFile.h"

#include "app/FileWriter.h"
#include "app/FxKnobs.h"
#include "app/History.h"
#include "app/SettingsList.h"
#include "app/StemAudio.h"
#include "base/PcmSample.h"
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
// The last line of a session with shared takes: without it some of their names may be missing
constexpr std::string_view kEndKey = "end", kEndValue = "1";
constexpr std::string_view kSnapshotKeys = "snapshot.", kArrangementKeys = "arrangement.";
constexpr char kEventMark = '|'; // between the parts of an arrangement's event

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

// The stems' levels, as "-60 0 0 -120". One that does not read leaves them full.
std::string levelsLine(const engine::StemLevels& levels)
{
    std::string line;
    for (const int level : levels)
        line += (line.empty() ? "" : " ") + std::to_string(level);
    return line;
}
engine::StemLevels levelsOfLine(std::string_view line)
{
    engine::StemLevels levels{};
    for (auto& level : levels)
    {
        const std::size_t end = std::min(line.find(' '), line.size());
        int v = 0;
        if (! parse(line.substr(0, end), v) || v <= engine::kLevelOff || v > engine::kStemLevelMax)
            return {};
        level = static_cast<std::int16_t>(v);
        line.remove_prefix(std::min(end + 1, line.size()));
    }
    return line.empty() ? levels : engine::StemLevels{};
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
    else if (field == "step")
        (void)parse(value, c.stepQuarters);
    else if (field == "slice_gap")
        (void)parseChoice(value, engine::SliceGap::PingPong, c.warp.gap);
    else if (field == "groove")
    {
        const auto vary = c.groove.varyBars; // a field of its own, in any order
        c.groove = grooveOfLine(value);
        c.groove.varyBars = vary;
    }
    else if (field == "vary")
    {
        int bars = 0;
        if (parse(value, bars) && engine::isVary(bars))
            c.groove.varyBars = static_cast<std::uint8_t>(bars);
    }
    else if (field == "stems") // only a split take has it
    {
        p.split = true;
        int on = 0;
        if (parse(value, on) && on >= 0 && on <= engine::kAllStems)
            c.stems = static_cast<engine::StemMask>(on);
    }
    else if (field == "stem_levels")
        c.stemLevels = levelsOfLine(value);
    else if (field.size() == 3 && field.substr(0, 2) == "fx" && field[2] >= '1' && field[2] < '1' + engine::kChainSlots)
        c.fx[static_cast<std::size_t>(field[2] - '1')] = fxOfLine(value, false);
}

// A file of the session's own folder
bool isPlainName(std::string_view file)
{
    return ! file.empty() && file.find_first_of("/\\") == std::string_view::npos;
}

// What a pad must hold to be a take: its file, and the beats in it
bool usable(const SavedPad& p)
{
    return (isPlainName(p.file) || isSharedTake(p.file)) && p.cutBeats > 0 && p.cutBeats <= engine::kLongestTake &&
           std::isfinite(p.cutFramesPerBeat) && p.cutFramesPerBeat > 0;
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
    within(c.level10, engine::kLevelOff, engine::kLevelMax10, rest.level10);
    within(c.cents, -engine::kCentsMax, engine::kCentsMax, rest.cents);
    within(c.filter, -engine::kFilterSteps, engine::kFilterSteps, rest.filter);
    within(c.position, -engine::kPositionMax, engine::kPositionMax, rest.position);
    within(c.start16, 0, 16 * 4 * engine::kLongestTake, rest.start16);
    within(c.lengthQuarters, 0, 4 * 4 * engine::kLongestTake, rest.lengthQuarters);
    if (! engine::isMarker(c.warp.markerQuarters))
        c.warp.markerQuarters = rest.warp.markerQuarters;
    if (! engine::isMarker(c.stepQuarters))
        c.stepQuarters = rest.stepQuarters;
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
struct Field
{
    std::string name, value;
};
// The knobs' fields, as setField reads them: always the same first ones, then the groove, stems and effects there are
std::vector<Field> controlFields(const engine::TakeControls& c, int countBeats)
{
    std::vector<Field> f{{"count_beats", std::to_string(countBeats)},
                         {"level", std::to_string(c.level10)},
                         {"pitch", std::to_string(c.cents)},
                         {"filter", std::to_string(c.filter)},
                         {"start", std::to_string(c.start16)},
                         {"length", std::to_string(c.lengthQuarters)},
                         {"position", std::to_string(c.position)},
                         {"warp", std::to_string(static_cast<int>(c.warp.mode))},
                         {"marker", std::to_string(c.warp.markerQuarters)},
                         {"slice_gap", std::to_string(static_cast<int>(c.warp.gap))}};
    if (c.stepQuarters != 0)
        f.push_back({"step", std::to_string(c.stepQuarters)});
    if (c.groove.on() || c.groove.disturb != 0)
        f.push_back({"groove", grooveLine(c.groove)});
    if (c.groove.varyBars != 0)
        f.push_back({"vary", std::to_string(c.groove.varyBars)});
    if (c.stemLevels != engine::StemLevels{})
        f.push_back({"stem_levels", levelsLine(c.stemLevels)});
    for (std::size_t k = 0; k < c.fx.size(); ++k)
        if (c.fx[k].type != engine::FxType::None)
            f.push_back({"fx" + std::to_string(k + 1), fxLine(c.fx[k])});
    return f;
}

// A pad's lines, each key after `prefix`
void putPad(std::string& out, std::string_view prefix, const SavedPad& p)
{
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
    for (const auto& f : controlFields(p.controls, p.countBeats))
        put(out, prefix, i, f.name.c_str(), f.value);
    if (p.split)
        put(out, prefix, i, "stems", std::to_string(p.controls.stems));
}

// A change of a pad on one line, with only the knobs that are not at rest
void putEvent(std::string& out, const Arrangement::Event& e)
{
    static const auto rest = controlFields({}, 0);
    const auto part = [&out](const std::string& text) { out.append(1, kEventMark).append(text); };
    out.append(kArrangementKeys).append("event=").append(number(e.beat));
    part(std::to_string(e.pad + 1));
    part(std::to_string(e.take + 1));
    part(e.on ? "1" : "0");
    const auto fields = controlFields(e.controls, e.countBeats);
    for (std::size_t i = 0; i < fields.size(); ++i)
        if (i >= rest.size() || fields[i].value != rest[i].value)
            part(fields[i].name + "=" + fields[i].value);
    if (e.controls.stems != engine::TakeControls{}.stems)
        part("stems=" + std::to_string(e.controls.stems));
    if (e.restart)
        part("restart=1");
    out += '\n';
}

// The same read back. False when it is damaged.
bool eventOfLine(std::string_view line, Arrangement::Event& e)
{
    const auto part = [&line]
    {
        const auto end = std::min(line.find(kEventMark), line.size());
        const auto p = line.substr(0, end);
        line.remove_prefix(std::min(end + 1, line.size()));
        return p;
    };
    int on = 0;
    if (! parse(part(), e.beat) || ! parse(part(), e.pad) || ! parse(part(), e.take) || ! parse(part(), on))
        return false;
    --e.pad;
    --e.take;
    e.on = on != 0;
    if (! std::isfinite(e.beat) || e.beat < 0 || e.pad < 0 || e.pad >= engine::kTakes || e.take < 0)
        return false;
    SavedPad knobs;
    while (! line.empty())
    {
        const auto p = part();
        if (p == "restart=1")
            e.restart = true;
        else if (const auto eq = p.find('='); eq != std::string_view::npos)
            setField(knobs, p.substr(0, eq), p.substr(eq + 1));
    }
    repair(knobs);
    e.controls = knobs.controls;
    e.countBeats = knobs.countBeats;
    return true;
}

// The pads read so far, of the session or of one snapshot, or the arrangement's takes
struct PadsRead
{
    std::size_t most = engine::kTakes;
    std::vector<SavedPad> pads{};
    std::vector<bool> seen{};

    // A line whose key, after its prefix, is pad.<n>.<field>. False when it is not a pad's.
    bool line(std::string_view key, std::string_view value)
    {
        if (key.substr(0, 4) != "pad.")
            return false;
        key.remove_prefix(4);
        const auto dot = key.find('.');
        int n = 0;
        if (dot == std::string_view::npos || ! parse(key.substr(0, dot), n) || n < 1 ||
            static_cast<std::size_t>(n) > most)
            return false;
        const auto i = static_cast<std::size_t>(n - 1);
        if (i >= pads.size())
        {
            pads.resize(i + 1);
            seen.resize(i + 1);
        }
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

struct ArrangementRead
{
    SavedArrangement out;
    PadsRead takes{kArrangementEvents};
    bool named = false, whole = true;

    void line(std::string_view key, std::string_view value)
    {
        named = true;
        int on = 0;
        if (key == "beats")
            (void)parse(value, out.beats);
        else if (key == "loop")
            out.loop = parse(value, on) && on != 0;
        else if (key == "event")
        {
            Arrangement::Event e;
            if (out.events.size() < 2 * kArrangementEvents && eventOfLine(value, e))
                out.events.push_back(e);
            else
                whole = false;
        }
        else
            takes.line(key, value);
    }
    // What is left of it once each event has its take. `all` is cleared when something is left out.
    SavedArrangement read(bool& all)
    {
        out.takes = takes.usablePads(whole);
        const auto lost = std::erase_if(out.events,
                                        [this](const Arrangement::Event& e)
                                        {
                                            return e.beat >= out.beats ||
                                                   std::none_of(out.takes.begin(), out.takes.end(),
                                                                [&e](const SavedPad& t) { return t.pad == e.take; });
                                        });
        const bool usable = out.beats >= 4 && out.beats <= kArrangementBeats && std::fmod(out.beats, 4) == 0 &&
                            ! out.events.empty(); // whole bars, as it is recorded
        all = all && whole && lost == 0 && (usable || ! named);
        return usable ? out : SavedArrangement{};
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

constexpr std::uint16_t kPcm = 1, kIeeeFloat = 3, kExtensible = 0xfffe;
constexpr std::uint16_t kChannels = 2;
constexpr std::uint32_t kWavHeader = 44;

void putWavHeader(std::string& out, std::uint16_t format, std::uint32_t sampleBytes, std::uint32_t frames,
                  std::uint32_t rate)
{
    const std::uint32_t frameBytes = kChannels * sampleBytes, data = frames * frameBytes;
    out += "RIFF";
    put32(out, kWavHeader - 8 + data);
    out += "WAVEfmt ";
    put32(out, 16);
    put16(out, format);
    put16(out, kChannels);
    put32(out, rate);
    put32(out, rate * frameBytes);
    put16(out, static_cast<std::uint16_t>(frameBytes));
    put16(out, static_cast<std::uint16_t>(8 * sampleBytes));
    out += "data";
    put32(out, data);
}
constexpr std::string_view kWav = ".wav";

// The name, in small letters, of the take a file is of: the file itself, a stem's, or what a failed write left
std::string takeOfFile(std::string_view name)
{
    std::string s = lowered(name);
    if (constexpr std::string_view left = kNewSuffix; s.ends_with(left))
        s.resize(s.size() - left.size());
    for (const auto stem : kStemNames)
        if (const std::string end = "-" + std::string(stem) + std::string(kWav); s.ends_with(end))
        {
            s.replace(s.size() - end.size(), end.size(), kWav);
            break;
        }
    return s;
}
} // namespace

std::string sharedTakeFile(int number)
{
    char buf[48];
    std::snprintf(buf, sizeof buf, "%s/take%06d.wav", kTakesFolder, number);
    return buf;
}

int sharedTakeNumber(std::string_view file)
{
    const std::string s = takeOfFile(file);
    int number = 0;
    return std::sscanf(s.c_str(), "takes/take%9d", &number) == 1 && number > 0 && s == sharedTakeFile(number) ? number
                                                                                                              : 0;
}

bool isSharedTake(std::string_view file)
{
    const int number = sharedTakeNumber(file);
    return number > 0 && file == sharedTakeFile(number);
}

std::optional<std::set<int>> sharedTakesOf(std::string_view text)
{
    std::set<int> out;
    int format = 0;
    bool ends = false;
    for (std::size_t at = 0; at < text.size();)
    {
        const auto end = std::min(text.find('\n', at), text.size());
        const auto line = parseConfigLine(text.substr(at, end - at));
        at = end + 1;
        if (std::string_view(line.key) == "format")
            (void)parse(line.value, format);
        else if (line.key == kEndKey)
            ends = line.value == kEndValue;
        else if (std::string_view(line.key).ends_with(".file"))
        {
            const auto file = decode(line.value);
            if (isSharedTake(file))
                out.insert(sharedTakeNumber(file));
            else if (! isPlainName(file))
                return std::nullopt;
        }
    }
    if (format < 1 || format > kSessionFormat || (format == kSessionFormat && ! ends))
        return std::nullopt;
    return out;
}

std::string stemFileName(const std::string& file, int stem)
{
    const std::string_view base(file.data(), file.size() - (file.ends_with(kWav) ? kWav.size() : 0));
    return std::string(base) + "-" + std::string(kStemNames.at(static_cast<std::size_t>(stem))) + std::string(kWav);
}

bool isOwnTakeFile(std::string_view name)
{
    std::string s = takeOfFile(name);
    if (int version = 0, at = 0; std::sscanf(s.c_str(), "v%6d-%n", &version, &at) == 1 && at > 0 && version > 1)
        s.erase(0, static_cast<std::size_t>(at));
    char whole[48] = {}; // the name its numbers make, with room for any two ints
    int take = 0, snapshot = 0;
    bool within = false;
    if (std::sscanf(s.c_str(), "arr%6d", &take) == 1)
    {
        within = take > 0;
        std::snprintf(whole, sizeof whole, "arr%03d.wav", take);
    }
    else if (std::sscanf(s.c_str(), "snap%2d-take%2d", &snapshot, &take) == 2)
    {
        within = snapshot > 0 && snapshot <= kSnapshots && take > 0 && take <= engine::kTakes;
        std::snprintf(whole, sizeof whole, "snap%02d-take%02d.wav", snapshot, take);
    }
    else if (std::sscanf(s.c_str(), "take%2d", &take) == 1)
    {
        within = take > 0 && take <= engine::kTakes;
        std::snprintf(whole, sizeof whole, "take%02d.wav", take);
    }
    return within && s == whole;
}

bool sameFileName(std::string_view a, std::string_view b)
{
    return lowered(a) == lowered(b);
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

// None for one that cannot be
static engine::LoopSpec loopOf(std::string_view value)
{
    engine::LoopSpec loop;
    const auto space = value.find(' ');
    if (space == std::string_view::npos || ! parse(value.substr(0, space), loop.length) ||
        ! parse(value.substr(space + 1), loop.start) || ! loop.valid())
        return {};
    return loop;
}

std::string sessionText(const std::vector<SavedPad>& pads, const std::vector<SavedSnapshot>& snapshots,
                        std::string_view name, const SavedArrangement& arrangement)
{
    const auto shared = [](const std::vector<SavedPad>& from)
    { return std::any_of(from.begin(), from.end(), [](const SavedPad& p) { return isSharedTake(p.file); }); };
    const bool shares =
        shared(pads) || shared(arrangement.takes) ||
        std::any_of(snapshots.begin(), snapshots.end(), [&shared](const SavedSnapshot& s) { return shared(s.pads); });
    const int format = shares ? kSessionFormat : arrangement.beats > 0 ? kArrangedSessionFormat : kPlainSessionFormat;
    std::string out = "# A Rephrase session: each pad's take and its settings\nformat=" + std::to_string(format) + "\n";
    out.append(kNameKey).append("=").append(encode(name)).append("\n");
    for (const auto& p : pads)
        putPad(out, "", p);
    for (const auto& s : snapshots)
    {
        const std::string prefix = std::string(kSnapshotKeys) + std::to_string(s.index + 1) + ".";
        out += prefix + "main=" + std::to_string(s.main) + "\n";
        if (s.loop.on())
            out += prefix + "loop=" + std::to_string(s.loop.length) + " " + std::to_string(s.loop.start) + "\n";
        for (const auto& p : s.pads)
            putPad(out, prefix, p);
    }
    if (arrangement.beats > 0)
    {
        const std::string prefix(kArrangementKeys);
        out += prefix + "beats=" + number(arrangement.beats) + "\n";
        out += prefix + "loop=" + (arrangement.loop ? "1" : "0") + "\n";
        for (const auto& t : arrangement.takes)
            putPad(out, prefix, t);
        for (const auto& e : arrangement.events)
            putEvent(out, e);
    }
    if (shares)
        out.append(kEndKey).append("=").append(kEndValue).append("\n");
    return out;
}

SavedSession parseSession(std::string_view text)
{
    SavedSession out;
    PadsRead pads;
    ArrangementRead arrangement;
    struct SnapshotRead
    {
        PadsRead pads{};
        bool stored = false, named = false;
        std::uint32_t main = 0;
        engine::LoopSpec loop{};
    };
    std::vector<SnapshotRead> snaps(kSnapshots);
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
        else if (key.starts_with(kArrangementKeys))
            arrangement.line(key.substr(kArrangementKeys.size()), line.value);
        else if (key.starts_with(kSnapshotKeys))
        {
            key.remove_prefix(kSnapshotKeys.size());
            const auto dot = key.find('.');
            int n = 0;
            if (dot == std::string_view::npos || ! parse(key.substr(0, dot), n) || n < 1 || n > kSnapshots)
                continue;
            auto& snap = snaps[static_cast<std::size_t>(n - 1)];
            key.remove_prefix(dot + 1);
            snap.named = true;
            if (key == "main")
                snap.stored = parse(line.value, snap.main);
            else if (key == "loop")
                snap.loop = loopOf(line.value);
            else
                snap.pads.line(key, line.value);
        }
        else
            pads.line(key, line.value);
    }
    if (out.format < 1)
        return {};
    out.pads = pads.usablePads(out.whole);
    for (std::size_t i = 0; i < snaps.size(); ++i)
        if (snaps[i].stored)
            out.snapshots.push_back(
                {static_cast<int>(i), snaps[i].main, snaps[i].pads.usablePads(out.whole), snaps[i].loop});
        else if (snaps[i].named)
            out.whole = false;
    out.arrangement = arrangement.read(out.whole);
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
    std::string kept; // most of a full session is its snapshots' and its arrangement's lines
    for (std::size_t at = 0; at < text.size();)
    {
        const auto end = std::min(text.find('\n', at), text.size());
        if (const auto line = text.substr(at, end - at);
            ! line.starts_with(kSnapshotKeys) && ! line.starts_with(kArrangementKeys))
            kept.append(line).append("\n");
        at = end + 1;
    }
    auto s = parseSession(kept);
    return sessionInfo(std::move(s.name), s.pads);
}

std::string wavBytes(const float* interleaved, std::uint32_t frames, std::uint32_t rate)
{
    const auto size = static_cast<std::size_t>(wavSize(frames));
    std::string out;
    out.reserve(size);
    putWavHeader(out, kIeeeFloat, sizeof(float), frames, rate);
    out.append(reinterpret_cast<const char*>(interleaved), size - kWavHeader);
    return out;
}

std::uint64_t wavSize(std::uint32_t frames) noexcept
{
    return kWavHeader + std::uint64_t{frames} * kChannels * sizeof(float);
}

std::string mixHeader(std::uint32_t frames, std::uint32_t rate)
{
    std::string out;
    putWavHeader(out, kPcm, kMixFrameBytes / kChannels, frames, rate);
    return out;
}

bool readWav(std::span<const std::byte> bytes, std::vector<float>& interleaved, std::uint32_t& rate)
{
    const auto* p = bytes.data();
    if (bytes.size() < 12 || ! tag(p, "RIFF") || ! tag(p + 8, "WAVE"))
        return false;
    int bits = 0; // of a sample, 0 until the format is known
    bool real = false;
    for (std::size_t at = 12; at + 8 <= bytes.size();)
    {
        const std::uint32_t size = get32(p + at + 4);
        const std::size_t body = at + 8;
        if (size > bytes.size() - body)
            return false;
        if (tag(p + at, "fmt "))
        {
            if (size < 16 || get16(p + body + 2) != kChannels)
                return false;
            std::uint16_t format = get16(p + body);
            if (format == kExtensible && size >= 26) // the format is in its GUID
                format = get16(p + body + 24);
            bits = get16(p + body + 14);
            real = format == kIeeeFloat;
            rate = get32(p + body + 4);
            const bool depth = real ? bits == 32 : format == kPcm && (bits == 16 || bits == 24 || bits == 32);
            if (! depth || rate == 0 || get16(p + body + 12) != kChannels * bits / 8)
                return false;
        }
        else if (tag(p + at, "data"))
        {
            const auto sample = static_cast<std::size_t>(bits / 8);
            if (sample == 0 || size == 0 || size % (kChannels * sample) != 0)
                return false;
            interleaved.resize(size / sample);
            if (real)
                std::memcpy(interleaved.data(), p + body, size);
            else
            {
                const auto* from = reinterpret_cast<const std::uint8_t*>(p + body);
                for (std::size_t i = 0; i < interleaved.size(); ++i, from += sample)
                    interleaved[i] = base::pcmSample(base::fileNumber(from, bits / 8, false), bits);
            }
            return true;
        }
        at = body + size + (size & 1);
    }
    return false;
}
} // namespace app
