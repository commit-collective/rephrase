#include "link/Nfs.h"

#include "base/Utf8.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <map>
#include <random>

namespace prolink
{
namespace rpc
{
void put32(std::vector<std::uint8_t>& out, std::uint32_t v)
{
    out.push_back(static_cast<std::uint8_t>(v >> 24));
    out.push_back(static_cast<std::uint8_t>(v >> 16));
    out.push_back(static_cast<std::uint8_t>(v >> 8));
    out.push_back(static_cast<std::uint8_t>(v));
}

std::uint32_t get32(const std::uint8_t* p)
{
    return static_cast<std::uint32_t>(p[0]) << 24 | static_cast<std::uint32_t>(p[1]) << 16 |
           static_cast<std::uint32_t>(p[2]) << 8 | p[3];
}

void putName(std::vector<std::uint8_t>& out, std::string_view name)
{
    std::vector<std::uint8_t> wide;
    const auto unit = [&wide](char32_t u)
    {
        wide.push_back(static_cast<std::uint8_t>(u & 0xff));
        wide.push_back(static_cast<std::uint8_t>(u >> 8 & 0xff));
    };
    for (std::size_t i = 0; i < name.size();)
    {
        const char32_t c = base::nextCodepoint(name, i);
        if (c >= 0x10000)
        {
            unit(0xD800 + ((c - 0x10000) >> 10));
            unit(0xDC00 + ((c - 0x10000) & 0x3ff));
        }
        else
            unit(c);
    }
    put32(out, static_cast<std::uint32_t>(wide.size()));
    out.insert(out.end(), wide.begin(), wide.end());
    while (out.size() % 4 != 0)
        out.push_back(0);
}
} // namespace rpc

namespace
{
constexpr std::uint32_t kPortmap = 100000, kMount = 100005, kNfs = 100003;
constexpr std::uint32_t kChunk = 2048; // bytes a read
constexpr std::size_t kWindow = 8;     // calls in flight
constexpr std::size_t kHandle = 32;    // an NFS version 2 file handle
constexpr std::uint32_t kNoEntry = 2;

double nowMs()
{
    using namespace std::chrono;
    return duration<double, std::milli>(steady_clock::now().time_since_epoch()).count();
}

std::string errorText(const char* what, std::uint32_t status)
{
    char text[64];
    std::snprintf(text, sizeof text, "%s: error %u", what, status);
    return text;
}
} // namespace

NfsClient::NfsClient(base::os::Ipv4 bind, base::os::Ipv4 player, std::uint16_t portmapPort,
                     const std::atomic<bool>* cancel)
    : player_(player), portmapPort_(portmapPort), cancel_(cancel), xid_(std::random_device{}())
{
    if (auto s = base::os::UdpSocket::open(bind, 0, false, false))
        socket_ = std::move(s.value());
}

base::Result<std::vector<NfsClient::Bytes>> NfsClient::calls(std::uint16_t port, std::uint32_t prog, std::uint32_t vers,
                                                             std::uint32_t proc, const std::vector<Bytes>& args)
{
    using R = base::Result<std::vector<Bytes>>;
    if (! socket_.valid())
        return R::failure("No socket for NFS");
    struct Waiting
    {
        std::size_t index;
        Bytes packet;
        double due;
        int tries;
    };
    std::vector<Bytes> out(args.size());
    std::map<std::uint32_t, Waiting> waiting;
    std::size_t next = 0;
    std::uint8_t buffer[9000];
    while (next < args.size() || ! waiting.empty())
    {
        if (cancel_ != nullptr && cancel_->load(std::memory_order_relaxed))
            return R::failure("Cancelled");
        const double now = nowMs();
        while (next < args.size() && waiting.size() < kWindow)
        {
            const std::uint32_t xid = ++xid_;
            Bytes p;
            // A call with no credentials: xid, CALL, RPC 2, the program, its version, the procedure, AUTH_NONE twice
            for (const std::uint32_t v : {xid, 0u, 2u, prog, vers, proc, 0u, 0u, 0u, 0u})
                rpc::put32(p, v);
            p.insert(p.end(), args[next].begin(), args[next].end());
            (void)socket_.send(p, player_, port);
            waiting[xid] = {next++, std::move(p), now + timeoutMs, 1};
        }
        double soonest = now + 2000;
        for (auto& [xid, w] : waiting)
        {
            if (w.due <= now)
            {
                if (w.tries >= tries)
                    return R::failure("The player does not answer", player_.text());
                ++w.tries;
                w.due = now + std::min(timeoutMs * double(1 << (w.tries - 1)), 2000.0);
                (void)socket_.send(w.packet, player_, port);
            }
            soonest = std::min(soonest, w.due);
        }
        (void)socket_.waitReadable(std::max(1, static_cast<int>(std::min(soonest - now, 100.0))));
        base::os::Ipv4 from;
        std::uint16_t fromPort = 0;
        // A few at a time: a flood of datagrams does not keep it from its deadlines and from being cancelled.
        for (int k = 0, n; k < 32 && (n = socket_.receive(buffer, from, fromPort)) >= 0; ++k)
        {
            if (n < 24 || ! (from == player_) || fromPort != port) // only the player's service answers
                continue;
            const auto it = waiting.find(rpc::get32(buffer));
            if (it == waiting.end())
                continue;
            if (rpc::get32(buffer + 4) != 1 || rpc::get32(buffer + 8) != 0)
                return R::failure("The player refused a call");
            const std::uint32_t verifier = rpc::get32(buffer + 16);
            const std::size_t at = 20 + verifier + (4 - verifier % 4) % 4;
            if (verifier > 400 || at + 4 > static_cast<std::size_t>(n))
                return R::failure("A reply does not read");
            if (const auto accepted = rpc::get32(buffer + at); accepted != 0)
                return R::failure(errorText("The player did not take a call", accepted));
            out[it->second.index].assign(buffer + at + 4, buffer + n);
            waiting.erase(it);
        }
    }
    return out;
}

base::Result<std::uint16_t> NfsClient::port(std::uint32_t prog, std::uint32_t vers)
{
    Bytes args;
    for (const std::uint32_t v : {prog, vers, 17u, 0u}) // over UDP
        rpc::put32(args, v);
    auto r = calls(portmapPort_, kPortmap, 2, 3, {args});
    if (! r)
        return r.error();
    const auto& got = r.value()[0];
    const std::uint32_t port = got.size() >= 4 ? rpc::get32(got.data()) : 0;
    if (port == 0 || port > 0xffff)
        return base::Result<std::uint16_t>::failure("The player has no NFS");
    return static_cast<std::uint16_t>(port);
}

base::Result<NfsClient::File> NfsClient::lookup(const Bytes& folder, std::string_view name, bool& missing)
{
    using R = base::Result<File>;
    Bytes args = folder;
    rpc::putName(args, name);
    auto r = calls(nfsPort_, kNfs, 2, 4, {args});
    if (! r)
        return r.error();
    const auto& got = r.value()[0];
    missing = got.size() >= 4 && rpc::get32(got.data()) == kNoEntry;
    if (got.size() < 4 + kHandle + 68 || rpc::get32(got.data()) != 0)
        return R::failure(got.size() >= 4 ? errorText("No such file", rpc::get32(got.data())) : "No such file");
    File f;
    f.handle.assign(got.begin() + 4, got.begin() + 4 + kHandle);
    const std::uint8_t* attributes =
        got.data() + 4 + kHandle; // 17 words: the size is the 6th, mtime's seconds the 14th
    f.size = rpc::get32(attributes + 4 * 5);
    f.mtime = rpc::get32(attributes + 4 * 13);
    return f;
}

base::Result<NfsClient::File> NfsClient::open(int slot, std::string_view path)
{
    using R = base::Result<File>;
    if (slot != kSlotSd && slot != kSlotUsb)
        return R::failure("Files are read from SD and USB only");
    if (mountPort_ == 0)
    {
        auto m = port(kMount, 1);
        if (! m)
            return m.error();
        auto n = port(kNfs, 2);
        if (! n)
            return n.error();
        mountPort_ = m.value();
        nfsPort_ = n.value();
    }
    Bytes args;
    rpc::putName(args, slot == kSlotSd ? "/B/" : "/C/");
    auto mounted = calls(mountPort_, kMount, 1, 1, {args});
    if (! mounted)
        return mounted.error();
    const auto& got = mounted.value()[0];
    if (got.size() < 4 + kHandle || rpc::get32(got.data()) != 0)
        return R::failure(got.size() >= 4 ? errorText("The player shares no such drive", rpc::get32(got.data()))
                                          : "The player shares no such drive");
    File f;
    f.handle.assign(got.begin() + 4, got.begin() + 4 + kHandle);
    bool first = true;
    while (! path.empty())
    {
        const auto cut = path.find('/');
        const auto part = path.substr(0, cut);
        path = cut == std::string_view::npos ? std::string_view{} : path.substr(cut + 1);
        if (part.empty())
            continue;
        bool missing = false;
        auto r = lookup(f.handle, part, missing);
        if (! r && missing && first && part == "PIONEER")
            r = lookup(f.handle, ".PIONEER", missing);
        if (! r)
            return r.error();
        f = std::move(r.value());
        first = false;
    }
    if (first)
        return R::failure("No file");
    return f;
}

base::Result<std::vector<std::uint8_t>> NfsClient::read(const File& file, std::size_t limit)
{
    if (file.size > limit)
        return base::Result<Bytes>::failure("The file is too large");
    return readPart(file, 0, file.size);
}

base::Result<std::vector<std::uint8_t>> NfsClient::readPart(const File& file, std::uint32_t from, std::size_t count)
{
    using R = base::Result<Bytes>;
    if (from > file.size || count > file.size - from)
        return R::failure("Past the end of the file");
    const std::uint32_t stop = from + static_cast<std::uint32_t>(count);
    Bytes data;
    data.reserve(count);
    constexpr std::uint32_t kBatch = kChunk * kWindow * 16;
    for (std::uint32_t done = from; done < stop;)
    {
        const std::uint32_t end = std::min(stop, done + kBatch);
        std::vector<Bytes> args;
        for (std::uint32_t at = done; at < end; at += kChunk)
        {
            Bytes a = file.handle;
            for (const std::uint32_t v : {at, kChunk, 0u})
                rpc::put32(a, v);
            args.push_back(std::move(a));
        }
        auto r = calls(nfsPort_, kNfs, 2, 6, args);
        if (! r)
            return r.error();
        std::uint32_t at = done;
        for (const auto& got : r.value())
        {
            // The status, the file's attributes (68 bytes), then the data as opaque bytes
            if (got.size() < 76 || rpc::get32(got.data()) != 0)
                return R::failure(errorText("Reading the file", got.size() >= 4 ? rpc::get32(got.data()) : 0));
            const std::uint32_t length = rpc::get32(got.data() + 72);
            const std::uint32_t want = std::min(kChunk, end - at);
            if (length < want || length > got.size() - 76) // short, or less than it says
                return R::failure("A read came back short");
            data.insert(data.end(), got.begin() + 76, got.begin() + 76 + want);
            at += want;
        }
        done = end;
    }
    return data;
}
} // namespace prolink
