// A track's title: export.pdb read as the analysis describes it, and a file read over NFS from a fake player on the
// loopback (the portmapper, MOUNT and NFS on one UDP socket, a reply lost now and then).
#include "base/os/Fpu.h"
#include "link/Library.h"
#include "link/Nfs.h"
#include "link/Titles.h"

#include <arpa/inet.h>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <netinet/in.h>
#include <poll.h>
#include <string>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>
#include <vector>

void base::os::setDenormalsFlushToZero(bool) noexcept {}

namespace
{
int failures = 0;
#define CHECK(x)                                                                                                       \
    do                                                                                                                 \
    {                                                                                                                  \
        if (! (x))                                                                                                     \
        {                                                                                                              \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #x);                                                   \
            ++failures;                                                                                                \
        }                                                                                                              \
    } while (0)

using Bytes = std::vector<std::uint8_t>;
constexpr std::size_t kPage = 4096;

void le16(Bytes& b, std::size_t at, std::uint32_t v)
{
    b[at] = static_cast<std::uint8_t>(v);
    b[at + 1] = static_cast<std::uint8_t>(v >> 8);
}
void le32(Bytes& b, std::size_t at, std::uint32_t v)
{
    le16(b, at, v & 0xffff);
    le16(b, at + 2, v >> 16);
}

Bytes shortAscii(const std::string& s)
{
    Bytes b{static_cast<std::uint8_t>(((s.size() + 1) << 1) | 1)};
    b.insert(b.end(), s.begin(), s.end());
    return b;
}

Bytes longUtf16(const std::u16string& s)
{
    Bytes b(4);
    b[0] = 0x90;
    le16(b, 1, static_cast<std::uint32_t>(4 + 2 * s.size()));
    for (const char16_t c : s)
    {
        b.push_back(static_cast<std::uint8_t>(c));
        b.push_back(static_cast<std::uint8_t>(c >> 8));
    }
    return b;
}

Bytes trackRow(std::uint32_t id, std::uint32_t artist, const Bytes& title, const std::string& analysis = {},
               const Bytes& file = {})
{
    Bytes row(0x88);
    le16(row, 0, 0x24);
    le32(row, 0x44, artist);
    le32(row, 0x48, id);
    le16(row, 0x54, 245);
    const Bytes empty = shortAscii(""), path = shortAscii(analysis);
    for (std::size_t i = 0; i < 21; ++i)
        le16(row, 0x5e + 2 * i, 0x88);
    le16(row, 0x5e + 2 * 14, static_cast<std::uint32_t>(0x88 + empty.size()));
    le16(row, 0x5e + 2 * 17, static_cast<std::uint32_t>(0x88 + empty.size() + path.size()));
    row.insert(row.end(), empty.begin(), empty.end());
    row.insert(row.end(), path.begin(), path.end());
    row.insert(row.end(), title.begin(), title.end());
    if (! file.empty())
    {
        le16(row, 0x5e + 2 * 20, static_cast<std::uint32_t>(row.size()));
        row.insert(row.end(), file.begin(), file.end());
    }
    return row;
}

Bytes artistRow(std::uint32_t id, const std::string& name)
{
    Bytes row(10);
    le16(row, 0, 0x60);
    le32(row, 4, id);
    row[8] = 3;
    row[9] = 10;
    const Bytes s = shortAscii(name);
    row.insert(row.end(), s.begin(), s.end());
    return row;
}

// A data page `n` of the table `type` with the rows, the last page of its table.
void dataPage(Bytes& pdb, std::uint32_t n, std::uint32_t type, const std::vector<Bytes>& rows)
{
    const std::size_t base = n * kPage;
    le32(pdb, base + 4, n);
    le32(pdb, base + 8, type);
    le32(pdb, base + 0x0c, n);
    pdb[base + 0x1b] = 0x24;
    le16(pdb, base + 0x18, static_cast<std::uint32_t>(rows.size()));
    std::size_t at = 0x28;
    for (std::size_t r = 0; r < rows.size(); ++r)
    {
        std::copy(rows[r].begin(), rows[r].end(), pdb.begin() + static_cast<long>(base + at));
        const std::size_t group = base + kPage - 36 * (r / 16 + 1), bit = r % 16;
        le16(pdb, group + 2 * (15 - bit), static_cast<std::uint32_t>(at - 0x28));
        le16(pdb, group + 32, pdb[group + 32] | pdb[group + 33] << 8 | 1u << bit);
        at += rows[r].size();
    }
}

Bytes makePdb(const Bytes& file = {})
{
    Bytes pdb(3 * kPage);
    le32(pdb, 4, kPage);
    le32(pdb, 8, 2);
    le32(pdb, 0x1c, 0); // tracks: page 1
    le32(pdb, 0x1c + 8, 1);
    le32(pdb, 0x1c + 12, 1);
    le32(pdb, 0x2c, 2); // artists: page 2
    le32(pdb, 0x2c + 8, 2);
    le32(pdb, 0x2c + 12, 2);
    dataPage(pdb, 1, 0,
             {trackRow(41, 7, shortAscii("Plain Title"), "/PIONEER/USBANLZ/P016/0000875E/ANLZ0000.DAT", file),
              trackRow(4097, 8, longUtf16(u"Café 音"), {}, longUtf16(u"/Contents/Café/音 𝄞.mp3"))});
    dataPage(pdb, 2, 2, {artistRow(7, "Some Artist"), artistRow(8, "Other")});
    return pdb;
}

Bytes listRow(std::uint32_t parent, std::uint32_t order, std::uint32_t id, bool folder, const std::string& name)
{
    Bytes row(0x14);
    le32(row, 0, parent);
    le32(row, 8, order);
    le32(row, 12, id);
    le32(row, 16, folder ? 1 : 0);
    const Bytes s = shortAscii(name);
    row.insert(row.end(), s.begin(), s.end());
    return row;
}

Bytes entryRow(std::uint32_t order, std::uint32_t track, std::uint32_t list)
{
    Bytes row(12);
    le32(row, 0, order);
    le32(row, 4, track);
    le32(row, 8, list);
    return row;
}

void testListing()
{
    Bytes pdb(5 * kPage);
    le32(pdb, 4, kPage);
    le32(pdb, 8, 4);
    const std::uint32_t types[] = {0, 2, 7, 8};
    for (std::uint32_t t = 0; t < 4; ++t)
    {
        le32(pdb, 0x1c + 16 * t, types[t]);
        le32(pdb, 0x1c + 16 * t + 8, t + 1);
        le32(pdb, 0x1c + 16 * t + 12, t + 1);
    }
    Bytes timed = trackRow(9, 7, shortAscii("beta"));
    le32(timed, 0x38, 12850);
    dataPage(pdb, 1, 0,
             {timed, trackRow(4, 7, shortAscii("Gamma")), trackRow(5, 0, shortAscii("Alpha")),
              trackRow(6, 0, shortAscii(""), {}, shortAscii("/Contents/x/delta.one.mp3"))});
    dataPage(pdb, 2, 2, {artistRow(7, "Some Artist")});
    // The folder 3 holds the list 1. The folder 8 holds itself, and is never reached
    dataPage(pdb, 3, 7,
             {listRow(0, 2, 2, false, "Second"), listRow(0, 1, 3, true, "Folder"), listRow(3, 0, 1, false, "Inside"),
              listRow(8, 0, 8, true, "Loop")});
    dataPage(pdb, 4, 8, {entryRow(2, 5, 1), entryRow(1, 9, 1), entryRow(3, 77, 1), entryRow(1, 4, 2)});

    const auto all = prolink::listTracks(pdb);
    CHECK(all.tracks.size() == 4);
    if (all.tracks.size() != 4)
        return;
    CHECK(all.tracks[0].title == "Alpha" && all.tracks[1].title == "beta");
    CHECK(all.tracks[2].title == "delta.one" && all.tracks[3].title == "Gamma");
    CHECK(all.tracks[1].id == 9 && all.tracks[1].artist == "Some Artist" && all.tracks[1].bpm == 128.5);
    CHECK(all.tracks[1].durationMs == 245000);
    CHECK(all.playlists.size() == 3);
    if (all.playlists.size() != 3)
        return;
    CHECK(all.playlists[0].name == "Folder" && all.playlists[0].folder && all.playlists[0].depth == 0);
    CHECK(all.playlists[1].name == "Inside" && ! all.playlists[1].folder && all.playlists[1].depth == 1);
    CHECK((all.playlists[1].tracks == std::vector<std::uint32_t>{1, 0})); // a track that is gone is left out
    CHECK(all.playlists[2].name == "Second" && (all.playlists[2].tracks == std::vector<std::uint32_t>{3}));
    for (std::size_t cut = 0; cut < pdb.size(); cut += 331)
        CHECK(prolink::listTracks(std::span(pdb).first(cut)).tracks.size() <= 4);
    le32(pdb, 0x1c + 12, 99); // the tracks' last page is never reached: their only page leads to itself
    CHECK(prolink::listTracks(pdb).tracks.size() == 4);
}

void testLibrary()
{
    {
        // A name far longer than any title is cut
        Bytes huge(3 * kPage);
        le32(huge, 4, kPage);
        le32(huge, 8, 1);
        le32(huge, 0x1c + 8, 1);
        le32(huge, 0x1c + 12, 1);
        Bytes title(4);
        title[0] = 0x40;
        le16(title, 1, 3000);
        title.resize(3000, 'x');
        dataPage(huge, 1, 0, {trackRow(1, 0, title)});
        const auto t = prolink::findTrack(huge, 1);
        CHECK(t && t->title.size() == 256);
    }
    const Bytes pdb = makePdb();
    const auto a = prolink::findTrack(pdb, 41);
    CHECK(a && a->title == "Plain Title" && a->artist == "Some Artist");
    CHECK(a && a->analysis == "/PIONEER/USBANLZ/P016/0000875E/ANLZ0000.DAT" && a->durationMs == 245000);
    const auto b = prolink::findTrack(pdb, 4097);
    CHECK(b && b->title == "Caf\xC3\xA9 \xE9\x9F\xB3" && b->artist == "Other");
    CHECK(a && a->file.empty());
    CHECK(b && b->file == "/Contents/Caf\xC3\xA9/\xE9\x9F\xB3 \xF0\x9D\x84\x9E.mp3");
    // The name goes back to the player as it was
    Bytes sent;
    prolink::rpc::putName(sent, b ? b->file : std::string{});
    const Bytes field = longUtf16(u"/Contents/Café/音 𝄞.mp3");
    CHECK(prolink::rpc::get32(sent.data()) == field.size() - 4);
    CHECK(std::equal(field.begin() + 4, field.end(), sent.begin() + 4));
    CHECK(! prolink::findTrack(pdb, 5));
    // A file cut short or broken reads as nothing, never out of bounds
    for (std::size_t cut : {0, 16, 0x30, 4096, 4200, 8190})
        CHECK(! prolink::findTrack(std::span(pdb).first(cut), 4097));
    Bytes broken = pdb;
    le16(broken, kPage + kPage - 36 + 30, 0xfff0); // the first row's offset, past the page
    CHECK(! prolink::findTrack(broken, 41));
}

// An analysis with only the preview
Bytes makeAnalysis()
{
    Bytes f{'P', 'M', 'A', 'I', 0, 0, 0, 28, 0, 0, 0x01, 0xC0};
    f.resize(28);
    for (const int b :
         {int{'P'}, int{'W'}, int{'A'}, int{'V'}, 0, 0, 0, 20, 0, 0, 0x01, 0xA4, 0, 0, 0x01, 0x90, 0, 1, 0, 0})
        f.push_back(static_cast<std::uint8_t>(b));
    f.resize(f.size() + 400, 0xE7);
    return f;
}

// The fake player: every program on one port, the drive's database and one track's analysis.
struct FakePlayer
{
    int fd = -1;
    std::uint16_t port = 0;
    Bytes file; // the database
    const Bytes analysis = makeAnalysis();
    std::mutex mutex; // of `file`
    struct Node
    {
        int parent;
        const char* name;
    };
    static constexpr int kPdb = 4, kDat = 8; // in nodes, whose numbers are the handles. 1 is the drive
    static constexpr Node kNodes[] = {{0, ""},          {0, ""},           {1, "PIONEER"},
                                      {2, "rekordbox"}, {3, "export.pdb"}, {2, "USBANLZ"},
                                      {5, "P016"},      {6, "0000875E"},   {7, "ANLZ0000.DAT"}};
    const Bytes& at(int node) const { return node == kDat ? analysis : file; }
    void put(Bytes f) // another drive
    {
        std::lock_guard lock(mutex);
        file = std::move(f);
    }
    std::atomic<bool> stop{false};
    bool shortReads = false; // a read says it holds more than it does
    bool otherPort = false;  // answers from another socket
    int other = ::socket(AF_INET, SOCK_DGRAM, 0);
    int calls = 0;
    std::thread thread;

    explicit FakePlayer(Bytes f) : file(std::move(f))
    {
        fd = ::socket(AF_INET, SOCK_DGRAM, 0);
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        (void)::bind(fd, reinterpret_cast<sockaddr*>(&a), sizeof a);
        socklen_t len = sizeof a;
        ::getsockname(fd, reinterpret_cast<sockaddr*>(&a), &len);
        port = ntohs(a.sin_port);
        thread = std::thread([this] { run(); });
    }
    ~FakePlayer()
    {
        stop = true;
        thread.join();
        ::close(fd);
        ::close(other);
    }

    static Bytes handle(std::uint8_t which)
    {
        Bytes h(32);
        h[0] = which;
        return h;
    }
    static Bytes name(const std::uint8_t* p, std::size_t n) // UTF-16LE to ASCII
    {
        Bytes out;
        for (std::size_t i = 0; i + 1 < n; i += 2)
            out.push_back(p[i]);
        return out;
    }
    void attributes(Bytes& out, std::uint32_t size)
    {
        for (int w = 0; w < 17; ++w)
            prolink::rpc::put32(out, w == 5 ? size : w == 13 ? 1234 : 0);
    }

    void run()
    {
        using prolink::rpc::get32;
        using prolink::rpc::put32;
        std::uint8_t in[2048];
        while (! stop)
        {
            pollfd p{fd, POLLIN, 0};
            if (::poll(&p, 1, 20) <= 0)
                continue;
            sockaddr_in from{};
            socklen_t len = sizeof from;
            const auto n = ::recvfrom(fd, in, sizeof in, 0, reinterpret_cast<sockaddr*>(&from), &len);
            if (n < 40)
                continue;
            std::lock_guard lock(mutex);
            if (++calls % 7 == 3) // lost: the client sends it again
                continue;
            const std::uint32_t prog = get32(in + 12), proc = get32(in + 20);
            const std::uint8_t* args = in + 40;
            Bytes out;
            for (const std::uint32_t v : {get32(in), 1u, 0u, 0u, 0u, 0u})
                put32(out, v);
            if (prog == 100000) // GETPORT: here
                put32(out, port);
            else if (prog == 100005) // MNT
            {
                const Bytes path = name(args + 4, get32(args));
                const bool usb = path == Bytes{'/', 'C', '/'};
                put32(out, usb ? 0 : 13);
                if (usb)
                {
                    const Bytes h = handle(1);
                    out.insert(out.end(), h.begin(), h.end());
                }
            }
            else if (prog == 100003 && proc == 4) // LOOKUP: folder handle, name
            {
                const std::uint8_t folder = args[0];
                const Bytes part = name(args + 36, get32(args + 32));
                int node = 0;
                for (int i = 2; i < static_cast<int>(std::size(kNodes)); ++i)
                    if (kNodes[i].parent == folder &&
                        part == Bytes(kNodes[i].name, kNodes[i].name + std::strlen(kNodes[i].name)))
                        node = i;
                put32(out, node != 0 ? 0 : 2);
                if (node != 0)
                {
                    const Bytes h = handle(static_cast<std::uint8_t>(node));
                    out.insert(out.end(), h.begin(), h.end());
                    attributes(out, node == kPdb || node == kDat ? static_cast<std::uint32_t>(at(node).size()) : 0);
                }
            }
            else if (prog == 100003 && proc == 6) // READ: handle, offset, count
            {
                const Bytes& data = this->at(args[0]);
                const std::uint32_t at = get32(args + 32), count = get32(args + 36);
                const std::size_t from_ = std::min<std::size_t>(at, data.size());
                const std::size_t to = std::min<std::size_t>(from_ + count, data.size());
                put32(out, 0);
                attributes(out, static_cast<std::uint32_t>(data.size()));
                put32(out, static_cast<std::uint32_t>(to - from_ + (shortReads ? 8 : 0)));
                out.insert(out.end(), data.begin() + static_cast<long>(from_), data.begin() + static_cast<long>(to));
                while (out.size() % 4)
                    out.push_back(0);
            }
            else
                put32(out, 1);
            (void)::sendto(otherPort ? other : fd, out.data(), out.size(), 0, reinterpret_cast<sockaddr*>(&from), len);
        }
    }
};

void testNfs()
{
    Bytes big = makePdb();
    big.resize(big.size() + 50000, 0x5a); // over many reads, the last one short
    FakePlayer player(big);
    prolink::NfsClient nfs({{127, 0, 0, 1}}, {{127, 0, 0, 1}}, player.port);
    nfs.timeoutMs = 20;
    auto f = nfs.open(prolink::kSlotUsb, "PIONEER/rekordbox/export.pdb");
    CHECK(f && f.value().size == big.size() && f.value().mtime == 1234);
    if (f)
    {
        auto data = nfs.read(f.value(), 1 << 20);
        CHECK(data && data.value() == big);
        if (data)
        {
            const auto t = prolink::findTrack(data.value(), 41);
            CHECK(t && t->title == "Plain Title");
        }
        CHECK(! nfs.read(f.value(), 1000)); // over the limit
        // A part, on no boundary of the reads, and up to the end
        for (const auto& [at, count] :
             {std::pair{5000u, 7001u}, {0u, 1u}, {static_cast<unsigned>(big.size()) - 9u, 9u}})
        {
            const auto part = nfs.readPart(f.value(), at, count);
            CHECK(part && std::equal(part.value().begin(), part.value().end(), big.begin() + at) &&
                  part.value().size() == count);
        }
        CHECK(! nfs.readPart(f.value(), static_cast<std::uint32_t>(big.size()) - 5, 6));
    }
    CHECK(! nfs.open(prolink::kSlotSd, "PIONEER/rekordbox/export.pdb"));
    CHECK(! nfs.open(prolink::kSlotUsb, "PIONEER/missing.pdb"));
    player.shortReads = true;
    if (f)
        CHECK(! nfs.read(f.value(), 1 << 20));
}

// Answers from another port than the one called are not taken.
void testStranger()
{
    FakePlayer player(makePdb());
    player.otherPort = true;
    prolink::NfsClient nfs({{127, 0, 0, 1}}, {{127, 0, 0, 1}}, player.port);
    nfs.timeoutMs = 5;
    nfs.tries = 2;
    CHECK(! nfs.open(prolink::kSlotUsb, "PIONEER/rekordbox/export.pdb"));
}

template <typename Done> bool waitFor(Done done)
{
    for (int i = 0; i < 2000; ++i)
    {
        if (done())
            return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return false;
}

// Another drive in the same slot whose tracks have the same numbers, and the same drive put back
void testSwappedDrive()
{
    using S = prolink::TitleAnswer::State;
    const auto pdbOf = [](const std::u16string& file, std::size_t more)
    {
        Bytes pdb = makePdb(longUtf16(file));
        pdb.resize(pdb.size() + more);
        return pdb;
    };
    FakePlayer player(pdbOf(u"/Contents/one.mp3", 0));
    prolink::Titles titles;
    titles.portmapPort = player.port;
    base::threads::ThreadMap map;
    CHECK(titles.start(map));
    const base::os::Ipv4 own{{127, 0, 0, 1}};
    const prolink::TrackKey key{{127, 0, 0, 1}, prolink::kUsbSlot, 41};
    constexpr int kListed = prolink::Titles::kListedWave;
    std::array<prolink::TrackKey, prolink::Titles::kWaves> keys{};
    keys[0] = keys[kListed] = key;
    titles.recheck(key.drive()); // nothing of it yet
    const auto ask = [&] { titles.wantWaves(own, keys); };
    const auto plays = [&](int i, const char* file)
    {
        ask();
        const auto a = titles.wave(i);
        return a.state == S::Found && a.wave->file == file;
    };
    CHECK(waitFor([&] { return plays(0, "/Contents/one.mp3") && plays(kListed, "/Contents/one.mp3"); }));
    const auto kept = titles.wave(0).wave;
    // The same drive with a track more
    player.put(pdbOf(u"/Contents/one.mp3", kPage));
    titles.recheck(key.drive());
    titles.wantList(own, key.drive()); // read after it or before it, the database is the new one
    CHECK(waitFor([&] { return titles.list().state == S::Found; }));
    CHECK(titles.wave(0).wave == kept && titles.wave(kListed).state == S::Found && ! titles.wave(kListed).gone);
    // Another one: the deck's track is read again, and the one picked from the old list is let go
    player.put(pdbOf(u"/Contents/two.mp3", 2 * kPage));
    titles.recheck(key.drive());
    CHECK(waitFor([&] { return plays(0, "/Contents/two.mp3"); }));
    CHECK(titles.wave(kListed).gone && titles.wave(kListed).wave == nullptr);
    keys[kListed] = {};
    ask();
    keys[kListed] = key; // picked from the new one
    CHECK(waitFor([&] { return plays(kListed, "/Contents/two.mp3"); }));
    titles.stop();
}

void testSilentPlayer()
{
    prolink::NfsClient nfs({{127, 0, 0, 1}}, {{127, 0, 0, 1}}, 9); // the discard port: nothing answers
    nfs.timeoutMs = 5;
    nfs.tries = 2;
    CHECK(! nfs.open(prolink::kSlotUsb, "PIONEER/rekordbox/export.pdb"));
}
} // namespace

int main()
{
    testLibrary();
    testListing();
    testNfs();
    testSilentPlayer();
    testStranger();
    testSwappedDrive();
    if (failures == 0)
        std::printf("titles: all passed\n");
    return failures == 0 ? 0 : 1;
}
