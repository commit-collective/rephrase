#include "link/Library.h"

#include <algorithm>
#include <map>
#include <unordered_map>
#include <utility>
#include <vector>

namespace prolink
{
namespace
{
constexpr std::uint32_t kTracks = 0, kArtists = 2, kPlaylists = 7, kEntries = 8; // table types
constexpr std::size_t kAnalysis = 14, kTitle = 17, kFile = 20; // the track row's 15th, 18th and 21st strings
constexpr std::size_t kTrackRow = 0x5e + 2 * 21;               // a track's row up to its strings
constexpr std::size_t kRows = 0x28;                            // where a data page's rows start
constexpr int kDeepest = 8;                                    // folders in folders

using Bytes = std::span<const std::uint8_t>;

bool has(Bytes d, std::size_t at, std::size_t n) noexcept
{
    return at <= d.size() && n <= d.size() - at;
}
std::uint32_t u8(Bytes d, std::size_t at) noexcept
{
    return has(d, at, 1) ? d[at] : 0;
}
std::uint32_t u16(Bytes d, std::size_t at) noexcept
{
    return has(d, at, 2) ? d[at] | d[at + 1] << 8 : 0;
}
std::uint32_t u32(Bytes d, std::size_t at) noexcept
{
    return has(d, at, 4) ? static_cast<std::uint32_t>(d[at] | d[at + 1] << 8 | d[at + 2] << 16) |
                               static_cast<std::uint32_t>(d[at + 3]) << 24
                         : 0;
}

void appendUtf8(std::string& out, char32_t c)
{
    if (c < 0x80)
        out += static_cast<char>(c);
    else if (c < 0x800)
    {
        out += static_cast<char>(0xC0 | c >> 6);
        out += static_cast<char>(0x80 | (c & 0x3F));
    }
    else if (c < 0x10000)
    {
        out += static_cast<char>(0xE0 | c >> 12);
        out += static_cast<char>(0x80 | (c >> 6 & 0x3F));
        out += static_cast<char>(0x80 | (c & 0x3F));
    }
    else
    {
        out += static_cast<char>(0xF0 | c >> 18);
        out += static_cast<char>(0x80 | (c >> 12 & 0x3F));
        out += static_cast<char>(0x80 | (c >> 6 & 0x3F));
        out += static_cast<char>(0x80 | (c & 0x3F));
    }
}

// Calls row(page, start) for each row present in the table of `type`, until it returns true.
template <typename Row> void eachRow(Bytes pdb, std::uint32_t type, Row row)
{
    const std::size_t size = u32(pdb, 4), tables = u32(pdb, 8);
    if (size < 0x100 || size > 0x10000 || tables > 64)
        return;
    std::uint32_t first = 0, last = 0;
    bool found = false;
    for (std::size_t t = 0; t < tables && ! found; ++t)
    {
        const std::size_t at = 0x1c + 16 * t;
        if (u32(pdb, at) == type && has(pdb, at, 16))
        {
            first = u32(pdb, at + 8);
            last = u32(pdb, at + 12);
            found = true;
        }
    }
    if (! found)
        return;
    const std::size_t pages = pdb.size() / size;
    std::vector<bool> read(pages);
    for (std::uint32_t n = first; n < pages && ! read[n];) // a chain that loops ends here
    {
        read[n] = true;
        const Bytes page = pdb.subspan(n * size, size);
        if (u32(page, 4) != n || u32(page, 8) != type)
            return;
        if ((page[0x1b] & 0x40) == 0) // a data page
        {
            const std::size_t offsets = (page[0x18] | page[0x19] << 8) & 0x1FFF;
            for (std::size_t r = 0; r < offsets; ++r)
            {
                const std::size_t group = r / 16, bit = r % 16;
                if (36 * (group + 1) > size)
                    break;
                const std::size_t base = size - 36 * (group + 1);
                if ((u16(page, base + 32) >> bit & 1) == 0)
                    continue;
                const std::size_t start = kRows + u16(page, base + 2 * (15 - bit));
                if (start < size && row(page, start))
                    return;
            }
        }
        if (n == last)
            return;
        n = u32(page, 0x0c);
    }
}

// One of a track row's strings, by its number
std::string trackString(Bytes page, std::size_t start, std::size_t number, std::size_t longest = kLongestText)
{
    return deviceString(page, start + u16(page, start + 0x5e + 2 * number), longest);
}

std::string artistName(Bytes page, std::size_t start)
{
    const bool far = u16(page, start) == 0x64; // a name further than 255 bytes into the row
    return deviceString(page, start + (far ? u16(page, start + 0x0a) : u8(page, start + 9)));
}

std::string nameOf(const std::string& path)
{
    const auto slash = path.rfind('/');
    std::string name = slash == std::string::npos ? path : path.substr(slash + 1);
    const auto dot = name.rfind('.');
    return dot == std::string::npos || dot == 0 ? name : name.substr(0, dot);
}

// Titles as a person sorts them: "a" is with "A"
bool titleBefore(const std::string& a, const std::string& b)
{
    const auto low = [](char c) { return static_cast<unsigned char>(c >= 'A' && c <= 'Z' ? c + 32 : c); };
    return std::lexicographical_compare(a.begin(), a.end(), b.begin(), b.end(),
                                        [&](char x, char y) { return low(x) < low(y); });
}

struct Node
{
    std::uint32_t id = 0, order = 0;
    ListedPlaylist list;
};
using Tree = std::unordered_map<std::uint32_t, std::vector<Node>>; // by the folder they are in

// The playlists of a folder and what is in its folders. A folder is taken out of the tree as it is read, so one that
// holds itself ends there.
void placeFolder(Tree& tree, std::uint32_t folder, int depth, std::vector<ListedPlaylist>& out)
{
    const auto it = tree.find(folder);
    if (it == tree.end() || depth > kDeepest)
        return;
    auto nodes = std::move(it->second);
    tree.erase(it);
    std::stable_sort(nodes.begin(), nodes.end(), [](const Node& a, const Node& b) { return a.order < b.order; });
    for (auto& n : nodes)
    {
        const bool inside = n.list.folder;
        n.list.depth = depth;
        out.push_back(std::move(n.list));
        if (inside)
            placeFolder(tree, n.id, depth + 1, out);
    }
}
} // namespace

std::string deviceString(Bytes data, std::size_t at, std::size_t longest)
{
    std::string out;
    if (! has(data, at, 1))
        return out;
    const std::uint8_t kind = data[at];
    if (kind & 1) // short ASCII: the length counts the flag byte
    {
        const std::size_t length = kind >> 1;
        if (length >= 1 && has(data, at, length))
            out.assign(reinterpret_cast<const char*>(data.data() + at + 1), length - 1);
        return out;
    }
    const std::size_t length = u16(data, at + 1); // the whole field: the flag, the length, a pad and the text
    if (length < 4 || ! has(data, at, length))
        return out;
    const Bytes text = data.subspan(at + 4, length - 4);
    if (kind == 0x90)
    {
        for (std::size_t i = 0; i + 1 < text.size(); i += 2)
        {
            char32_t c = static_cast<char32_t>(text[i] | text[i + 1] << 8);
            if (c >= 0xD800 && c < 0xDC00 && i + 3 < text.size())
            {
                const char32_t low = static_cast<char32_t>(text[i + 2] | text[i + 3] << 8);
                if (low >= 0xDC00 && low < 0xE000)
                {
                    c = 0x10000 + ((c - 0xD800) << 10) + (low - 0xDC00);
                    i += 2;
                }
            }
            if (c == 0)
                break;
            appendUtf8(out, c >= 0xD800 && c < 0xE000 ? U'\uFFFD' : c);
            if (out.size() >= longest)
                break;
        }
    }
    else
        out.assign(reinterpret_cast<const char*>(text.data()), std::min(text.size(), longest));
    return out;
}

std::optional<TrackText> findTrack(Bytes pdb, std::uint32_t id)
{
    std::optional<TrackText> track;
    std::uint32_t artist = 0;
    eachRow(pdb, kTracks,
            [&](Bytes page, std::size_t start)
            {
                if (! has(page, start, kTrackRow) || u32(page, start + 0x48) != id)
                    return false;
                track.emplace();
                track->title = trackString(page, start, kTitle);
                track->analysis = trackString(page, start, kAnalysis);
                track->file = trackString(page, start, kFile, kLongestPath);
                track->durationMs = u16(page, start + 0x54) * 1000;
                artist = u32(page, start + 0x44);
                return true;
            });
    if (track && artist != 0)
        eachRow(pdb, kArtists,
                [&](Bytes page, std::size_t start)
                {
                    if (! has(page, start, 0x0c) || u32(page, start + 4) != artist)
                        return false;
                    track->artist = artistName(page, start);
                    return true;
                });
    return track;
}

Listing listTracks(Bytes pdb)
{
    std::unordered_map<std::uint32_t, std::string> artists;
    eachRow(pdb, kArtists,
            [&](Bytes page, std::size_t start)
            {
                if (has(page, start, 0x0c))
                    artists[u32(page, start + 4)] = artistName(page, start);
                return false;
            });
    Listing all;
    eachRow(pdb, kTracks,
            [&](Bytes page, std::size_t start)
            {
                if (! has(page, start, kTrackRow) || u32(page, start + 0x48) == 0)
                    return false;
                ListedTrack t;
                t.id = u32(page, start + 0x48);
                t.title = trackString(page, start, kTitle);
                if (t.title.empty())
                    t.title = nameOf(trackString(page, start, kFile, kLongestPath));
                if (const auto a = artists.find(u32(page, start + 0x44)); a != artists.end())
                    t.artist = a->second;
                t.bpm = u32(page, start + 0x38) / 100.0;
                t.durationMs = u16(page, start + 0x54) * 1000;
                all.tracks.push_back(std::move(t));
                return false;
            });
    std::stable_sort(all.tracks.begin(), all.tracks.end(),
                     [](const ListedTrack& a, const ListedTrack& b) { return titleBefore(a.title, b.title); });

    std::unordered_map<std::uint32_t, std::uint32_t> places;
    for (std::size_t i = 0; i < all.tracks.size(); ++i)
        places[all.tracks[i].id] = static_cast<std::uint32_t>(i);
    std::unordered_map<std::uint32_t, std::multimap<std::uint32_t, std::uint32_t>> entries; // a playlist's, in order
    eachRow(pdb, kEntries,
            [&](Bytes page, std::size_t start)
            {
                if (! has(page, start, 12))
                    return false;
                if (const auto t = places.find(u32(page, start + 4)); t != places.end())
                    entries[u32(page, start + 8)].emplace(u32(page, start), t->second);
                return false;
            });
    Tree tree;
    eachRow(pdb, kPlaylists,
            [&](Bytes page, std::size_t start)
            {
                if (! has(page, start, 0x15))
                    return false;
                Node n;
                n.id = u32(page, start + 0x0c);
                n.order = u32(page, start + 8);
                n.list.folder = u32(page, start + 0x10) != 0;
                n.list.name = deviceString(page, start + 0x14);
                for (const auto& [order, track] : entries[n.id])
                    n.list.tracks.push_back(track);
                tree[u32(page, start)].push_back(std::move(n));
                return false;
            });
    placeFolder(tree, 0, 0, all.playlists);
    return all;
}
} // namespace prolink
